// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#pragma once
#include "schema_metadata.h"

struct StepValue {
    Token token = Token::EMPTY;
    std::string text, type;
    std::vector<StepValue> values;
    uint32_t reference = 0;
};
static StepValue ReadValue(Loader& loader,int depth=0) {
    Require(depth<64,"STEP value nesting exceeds limit");
    StepValue v; v.token=loader.GetTokenType();
    switch(v.token) {
    case Token::STRING: case Token::ENUM: case Token::LABEL:
        loader.StepBack(); v.text=loader.GetDecodedStringArgument();
        if(v.token==Token::LABEL) { v.type=v.text; auto inner=ReadValue(loader,depth+1); Require(inner.token==Token::SET_BEGIN,"Expected typed value list"); v.values=std::move(inner.values); }
        break;
    case Token::INTEGER: case Token::REAL:
        loader.StepBack(); v.text=std::string(loader.GetDoubleArgumentAsString()); break;
    case Token::REF: loader.StepBack(); v.reference=loader.GetRefArgument(); break;
    case Token::SET_BEGIN:
        while(true) { auto child=ReadValue(loader,depth+1); if(child.token==Token::SET_END) break; Require(child.token!=Token::LINE_END,"Unterminated STEP list"); v.values.push_back(std::move(child)); } break;
    case Token::EMPTY: case Token::UNKNOWN: case Token::SET_END: case Token::LINE_END: break;
    default: throw std::runtime_error("Unsupported STEP token");
    }
    return v;
}
static std::vector<StepValue> Arguments(Loader& loader,uint32_t id) {
    const auto count=loader.GetNoLineArguments(id);
    std::vector<StepValue> result; result.reserve(count);
    if(count) {
        loader.MoveToLineArgument(id,0);
        // web-ifc's generated constructors omit EXPRESS derived (*) arguments.
        for(uint32_t i=0;i<count;i++) { auto value=ReadValue(loader); if(value.token!=Token::UNKNOWN) result.push_back(std::move(value)); }
    }
    return result;
}
static const StepValue& Unwrap(const StepValue& v) {
    if(v.token==Token::LABEL) { Require(v.values.size()==1,"Expected one typed scalar"); return Unwrap(v.values[0]); }
    return v;
}
static std::string ScalarJson(const StepValue& value,const std::string& declaredType) {
    const auto& v=Unwrap(value);
    if(v.token==Token::STRING) return Quote(v.text);
    if(v.token==Token::INTEGER || v.token==Token::REAL) {
        auto text=v.text; std::replace(text.begin(),text.end(),'D','E');
        const double n=std::stod(text); Require(std::isfinite(n),"Non-finite IFC attribute");
        std::ostringstream s; s << std::setprecision(17) << n; return s.str();
    }
    if(v.token==Token::ENUM) {
        if(declaredType=="IFCBOOLEAN" || declaredType=="IFCLOGICAL" || value.type=="IFCBOOLEAN" || value.type=="IFCLOGICAL") {
            if(v.text=="T") return "true"; if(v.text=="F") return "false"; return "null";
        }
        return Quote(v.text);
    }
    if(v.token==Token::SET_BEGIN) {
        std::string json="["; bool first=true;
        for(const auto& child:v.values) { if(!first) json+=","; first=false; json+=ScalarJson(child,declaredType); }
        return json+"]";
    }
    Require(v.token==Token::EMPTY,"Unsupported IFC attribute value"); return "null";
}
static std::string AttributeType(const StepValue& v,const std::string& declared) {
    if(!v.type.empty()) return v.type;
    if(declared=="UNDEFINED") {
        if(v.token==Token::INTEGER || v.token==Token::REAL) {const auto n=std::stod(v.text);return std::floor(n)==n?"IFCINTEGER":"IFCREAL";}
        if(v.token==Token::STRING || v.token==Token::ENUM) return "IFCLABEL";
    }
    if(declared.find("ENUM")!=std::string::npos || declared=="IFCSIPREFIX" || declared=="IFCSIUNITNAME") return "IFCLABEL";
    return declared;
}
struct DataItem {
    uint32_t id=0,type=0;
    std::string category,guid;
    std::vector<std::string> attributes;
};
struct IfcData {
    Loader& loader;
    S::IfcSchemaManager& schema;
    std::string schemaName;
    std::string sourceSchemaName;
    std::map<uint32_t,std::vector<StepValue>> args;
    std::map<uint32_t,std::map<std::string,std::vector<uint32_t>>> relations;
    std::vector<DataItem> items;
    std::map<uint32_t,size_t> indices;
    std::set<uint32_t> activePlacements;
    const std::vector<StepValue>& GetArgs(uint32_t id) {
        if(!args.contains(id)) { Require(loader.IsValidExpressID(id),"Reference to missing IFC entity"); args[id]=Arguments(loader,id); }
        return args.at(id);
    }
    const std::vector<IfcField>& Fields(uint32_t id) {
        auto it=IfcFields.find(schemaName+":"+Category(schema,loader.GetLineType(id)));
        if(it==IfcFields.end()) throw std::runtime_error("Missing schema metadata for #"+std::to_string(id));
        return it->second;
    }
    StepValue Get(uint32_t id,const std::string& name) {
        if(!id) return {};
        const auto& fields=Fields(id); const auto& values=GetArgs(id);
        for(size_t i=0;i<fields.size();i++) if(fields[i].name==name) return i<values.size()?values[i]:StepValue{};
        return {};
    }
    std::vector<uint32_t> References(const StepValue& value) {
        if(value.token==Token::REF) return {value.reference};
        std::vector<uint32_t> ids;
        if(value.token==Token::SET_BEGIN) for(const auto& v:value.values) { auto child=References(v); ids.insert(ids.end(),child.begin(),child.end()); }
        return ids;
    }
    void Relate(uint32_t id,const std::string& name,const std::vector<uint32_t>& targets) {
        if(targets.empty()) return;
        auto& dst=relations[id][name]; dst.insert(dst.end(),targets.begin(),targets.end());
    }
    double AbsoluteElevation(uint32_t placement,int depth=0) {
        Require(depth<128 && activePlacements.insert(placement).second,"Cyclic/deep IFC placement");
        double z=0;
        const auto relative=Get(placement,"RelativePlacement").reference;
        if(relative) {
            const auto location=Get(relative,"Location").reference;
            if(location) { const auto coordinates=Get(location,"Coordinates"); if(coordinates.values.size()>2) z=std::stod(ScalarJson(coordinates.values[2],"IFCLENGTHMEASURE")); }
        }
        const auto parent=Get(placement,"PlacementRelTo").reference;
        if(parent) z+=AbsoluteElevation(parent,depth+1);
        activePlacements.erase(placement); return z;
    }
    void Process(const std::vector<uint32_t>& geometryIds,double lengthFactor) {
        auto ids=loader.GetAllLines(); std::sort(ids.begin(),ids.end());
        std::vector<uint32_t> order=geometryIds;
        std::set<uint32_t> visited(order.begin(),order.end());
        for(auto id:ids) if(DataClasses.contains(loader.GetLineType(id)) && visited.insert(id).second) order.push_back(id);
        const std::set<std::string> excluded{"Representation","ObjectPlacement","CompositionType","OwnerHistory"};
        for(auto id:order) {
            DataItem item{id,loader.GetLineType(id),Category(schema,loader.GetLineType(id)),{}, {}};
            const auto& fields=Fields(id); auto values=GetArgs(id);
            Require(values.size()<=fields.size(),"Entity has more arguments than pinned schema metadata");
            if(item.category=="IFCSITE" || item.category=="IFCBUILDINGSTOREY") {
                const auto placement=Get(id,"ObjectPlacement").reference;
                if(placement) for(size_t i=0;i<fields.size();i++) if(std::string(fields[i].name)==(item.category=="IFCSITE"?"RefElevation":"Elevation")) {
                    while(values.size()<=i) values.push_back({});
                    values[i].token=Token::REAL; values[i].type="IFCLENGTHMEASURE";
                    std::ostringstream n; n<<std::setprecision(17)<<AbsoluteElevation(placement)*lengthFactor; values[i].text=n.str();
                }
            }
            for(size_t i=0;i<values.size();i++) {
                const auto& v=values[i]; const std::string name=fields[i].name,declared=fields[i].type;
                if(excluded.contains(name) || v.token==Token::EMPTY) continue;
                if(name=="GlobalId") { item.guid=Unwrap(v).text; continue; }
                if(v.token==Token::REF) { Relate(id,name,{v.reference}); continue; }
                if(v.token==Token::SET_BEGIN) {
                    if(!IfcArrayWrappers.contains(schemaName+":"+declared)) relations[id].try_emplace(name);
                    std::vector<StepValue> plain;
                    for(const auto& child:v.values) { if(child.token==Token::REF) Relate(id,name,{child.reference}); else plain.push_back(child); }
                    if(!plain.empty()) {
                        StepValue array=v; array.values=plain;
                        item.attributes.push_back("["+Quote(name)+","+ScalarJson(array,declared)+","+Quote(AttributeType(plain[0],declared))+"]");
                    }
                } else item.attributes.push_back("["+Quote(name)+","+ScalarJson(v,declared)+","+Quote(AttributeType(v,declared))+"]");
            }
            for(const auto& def:IfcDefaultRelations) if(std::string(def.entity)==schemaName+":"+item.category) Relate(id,def.name,{def.target});
            indices[id]=items.size(); items.push_back(std::move(item));
        }
        for(const auto& rule:IfcRelationRules) for(auto id:loader.GetExpressIDsWithType(rule.type)) {
            const auto& fields=Fields(id); const auto& values=GetArgs(id);
            std::vector<uint32_t> relating,related;
            for(size_t i=0;i<std::min(fields.size(),values.size());i++) {
                const std::string name=fields[i].name;
                if(name.starts_with("Relating")) relating=References(values[i]);
                if(name.starts_with("Related")) related=References(values[i]);
            }
            for(auto parent:relating) { Relate(parent,rule.relating,related); for(auto child:related) Relate(child,rule.related,{parent}); }
        }
    }
    Offset<F::SpatialStructure> Spatial(Builder& b) {
        std::set<uint32_t> visited;
        std::function<Offset<F::SpatialStructure>(uint32_t,int)> tree=[&](uint32_t id,int depth) {
            Require(depth<128,"Spatial hierarchy depth exceeds limit"); visited.insert(id);
            std::vector<Offset<F::SpatialStructure>> children;
            for(const auto* name:{"IsDecomposedBy","ContainsElements","ReferencesElements","IsNestedBy"}) {
                auto parent=relations.find(id); if(parent==relations.end()) continue;
                auto list=parent->second.find(name); if(list==parent->second.end()) continue;
                for(auto child:list->second) if(indices.contains(child) && !visited.contains(child)) children.push_back(tree(child,depth+1));
            }
            return F::CreateSpatialStructure(b,id,b.CreateString(Category(schema,loader.GetLineType(id))),b.CreateVector(children));
        };
        std::vector<Offset<F::SpatialStructure>> roots;
        for(auto id:loader.GetExpressIDsWithType(S::IFCPROJECT)) if(!visited.contains(id)) roots.push_back(tree(id,0));
        return F::CreateSpatialStructure(b,flatbuffers::nullopt,b.CreateString("IFCPROJECT"),b.CreateVector(roots));
    }
    std::string HeaderStrings(uint32_t type) {
        const auto lines=loader.GetHeaderLinesWithType(type); std::vector<std::string> strings;
        std::function<void(const StepValue&)> collect=[&](const StepValue& v) {if(v.token==Token::STRING) strings.push_back(v.text);for(const auto& child:v.values) collect(child);};
        if(!lines.empty()) {
            loader.MoveToHeaderLineArgument(lines[0],0);
            for(int i=0;i<128;i++) {auto v=ReadValue(loader);if(v.token==Token::SET_END || v.token==Token::LINE_END) break;collect(v);}
        }
        std::string json="[";for(size_t i=0;i<strings.size();i++) {if(i) json+=",";json+=Quote(strings[i]);}return json+"]";
    }
    std::string Crs() {
        auto crs=loader.GetExpressIDsWithType(S::IFCPROJECTEDCRS);
        if(crs.empty()) crs=loader.GetExpressIDsWithType(S::IFCCOORDINATEREFERENCESYSTEM);
        if(crs.empty()) return "null";
        const auto id=crs[0];std::string json="{";
        for(const auto& [key,field]:std::vector<std::pair<std::string,std::string>>{{"name","Name"},{"description","Description"},{"geodeticDatum","GeodeticDatum"},{"verticalDatum","VerticalDatum"},{"mapProjection","MapProjection"},{"mapZone","MapZone"}}) {
            if(json.size()>1) json+=",";json+=Quote(key)+":"+ScalarJson(Get(id,field),"IFCLABEL");
        }
        const auto unit=Get(id,"MapUnit").reference;
        json+=",\"mapUnit\":"+(unit?ScalarJson(Get(unit,"Name"),"IFCLABEL"):"null");
        auto conversions=loader.GetExpressIDsWithType(S::IFCMAPCONVERSION);
        json+=",\"mapConversion\":";
        if(conversions.empty()) json+="null";
        else {
            std::string conversion="{";
            for(const auto& [key,field,fallback]:std::vector<std::tuple<std::string,std::string,std::string>>{{"eastings","Eastings","0"},{"northings","Northings","0"},{"orthogonalHeight","OrthogonalHeight","0"},{"xAxisAbscissa","XAxisAbscissa","1"},{"xAxisOrdinate","XAxisOrdinate","0"},{"scale","Scale","1"}}) {
                if(conversion.size()>1) conversion+=",";
                const auto v=Get(conversions[0],field); conversion+=Quote(key)+":"+(v.token==Token::EMPTY?fallback:ScalarJson(v,"IFCREAL"));
            }
            json+=conversion+"}";
        }
        return json+"}";
    }
    Offset<F::Model> Serialize(Builder& b,Offset<F::Meshes> meshes) {
        std::vector<uint32_t> ids,guidItems; std::vector<std::string> categories,guids;
        std::vector<Offset<F::Attribute>> attributes;
        for(const auto& item:items) {
            ids.push_back(item.id); categories.push_back(item.category); attributes.push_back(F::CreateAttribute(b,Strings(b,item.attributes)));
            if(!item.guid.empty()) { guids.push_back(item.guid); guidItems.push_back(item.id); }
        }
        std::vector<int32_t> relationItems; std::vector<Offset<F::Relation>> rels;
        for(const auto& [id,data]:relations) {
            std::vector<std::string> encoded;
            for(const auto& [name,targets]:data) { std::string json="["+Quote(name); for(auto target:targets) json+=","+std::to_string(target); encoded.push_back(json+"]"); }
            relationItems.push_back(static_cast<int32_t>(id)); rels.push_back(F::CreateRelation(b,Strings(b,encoded)));
        }
        auto spatial=Spatial(b);
        auto metadata=b.CreateString("{\"schema\":"+Quote(sourceSchemaName)+",\"names\":"+HeaderStrings(S::FILE_NAME)+",\"descriptions\":"+HeaderStrings(S::FILE_DESCRIPTION)+",\"crs\":"+Crs()+",\"generator\":\"FragmentsUnreal/native-ifc-experimental\",\"version\":\"0.2.0\",\"targetSchema\":\"3.6.1\"}");
        return F::CreateModel(b,metadata,Strings(b,guids),b.CreateVector(guidItems),loader.GetMaxExpressId()+1,b.CreateVector(ids),Strings(b,categories),meshes,
            b.CreateVector(attributes),b.CreateVector(rels),b.CreateVector(relationItems),b.CreateString(loader.GenerateUUID()),spatial);
    }
};
