// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
// Experimental native IFC -> Fragments 3.6.1 converter. No JS/WASM runtime.
#include <algorithm>
#include <array>
#include <climits>
#include <cstdlib>
#include <cmath>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iostream>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>
#include <vector>
#include "web-ifc/modelmanager/ModelManager.h"
#include "web-ifc/geometry/IfcGeometryProcessor.h"
#include "spdlog/spdlog.h"
#include "spdlog/sinks/stdout_color_sinks.h"
#include <Windows.h>
#include "fragments361_generated.h"
namespace F=Fragments361;
namespace S=webifc::schema;
using Loader=webifc::parsing::IfcLoader;
using Token=webifc::parsing::IfcTokenType;
using Builder=flatbuffers::FlatBufferBuilder;
template<class T> using Offset=flatbuffers::Offset<T>;
static void Require(bool ok,const char* message) { if(!ok) throw std::runtime_error(message); }
// Match Unreal's FragmentsSchema verifier. Triangle profiles are tables; real
// buildings can exceed FlatBuffers' default one-million-table traversal budget.
// Keep depth, alignment, offsets and all generated 3.6.1 checks enabled.
static flatbuffers::Verifier::Options VerificationOptions() {
    flatbuffers::Verifier::Options options;
    options.max_tables=std::numeric_limits<flatbuffers::uoffset_t>::max();
    return options;
}
static std::string Quote(const std::string& value) {
    std::ostringstream s; s << '"';
    for(unsigned char c:value) {
        if(c=='"' || c=='\\') s << '\\' << c;
        else if(c<32) s << "\\u" << std::hex << std::setw(4) << std::setfill('0') << unsigned(c);
        else s << c;
    }
    return s.str()+'"';
}
// stdout is reserved for protocol events. All engine diagnostics go to stderr.
static std::ostream* Protocol=nullptr;
static void Progress(double fraction) {
    if(Protocol) *Protocol<<"{\"protocolVersion\":1,\"type\":\"progress\",\"fraction\":"<<fraction<<"}\n"<<std::flush;
}
static void WriteNew(const std::filesystem::path& path,const void* bytes,size_t size,bool& owned) {
    HANDLE file=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    Require(file!=INVALID_HANDLE_VALUE,"Cannot create converter output");
    owned=true;
    bool ok=true;
    auto cursor=static_cast<const uint8_t*>(bytes);
    while(size && ok) {
        DWORD written=0,chunk=static_cast<DWORD>(std::min<size_t>(size,1024*1024));
        ok=WriteFile(file,cursor,chunk,&written,nullptr) && written==chunk;
        cursor+=written;size-=written;
    }
    if(ok) ok=FlushFileBuffers(file)!=FALSE;
    CloseHandle(file);
    if(!ok) { DeleteFileW(path.c_str());throw std::runtime_error("Output write failed"); }
}
static Offset<flatbuffers::Vector<Offset<flatbuffers::String>>> Strings(Builder& b,const std::vector<std::string>& values) {
    std::vector<Offset<flatbuffers::String>> result;
    for(const auto& v:values) result.push_back(b.CreateSharedString(v));
    return b.CreateVector(result);
}
static F::FloatVector V(const glm::dvec3& p) { return {float(p.x),float(p.y),float(p.z)}; }
static F::Transform Transform(const glm::dmat4& m) { return {F::DoubleVector(m[3].x,m[3].y,m[3].z),V(glm::dvec3(m[0])),V(glm::dvec3(m[1]))}; }
static std::string Category(const S::IfcSchemaManager& schema,uint32_t type) {
    auto name=schema.IfcTypeCodeToType(type);
    std::transform(name.begin(),name.end(),name.begin(),[](unsigned char c){return char(std::toupper(c));}); return name;
}
#include "IfcData.h"

struct NativeMeshes {
    Builder& b;
    std::vector<Offset<F::Shell>> shells;
    std::vector<Offset<F::CircleExtrusion>> extrusions;
    std::vector<F::Representation> representations;
    std::vector<F::Sample> samples;
    std::vector<F::Material> materials;
    std::vector<F::Transform> transforms;
    std::map<std::array<uint8_t,4>,uint32_t> materialMap;
    std::map<std::string,uint32_t> geometryMap;
    std::vector<uint32_t> items;
    size_t triangles=0;
    Offset<F::CircleExtrusion> Circle(const webifc::geometry::SweptDiskSolid& swept,const glm::dvec3& scale) {
        Require(std::abs(scale.x-scale.y)<1e-9 && std::abs(scale.x-scale.z)<1e-9,"Non-uniform swept-disk scale is not supported");
        std::vector<F::Wire> wires; std::vector<F::CircleCurve> curves;
        std::vector<uint32_t> order; std::vector<int8_t> parts;
        for(const auto& axis:swept.axis) for(size_t j=0;j+1<axis.points.size();j++) {
            size_t end=j;
            for(size_t k=0;k+1<axis.arcSegments.size();k+=2) if(axis.arcSegments[k]==j) {end=axis.arcSegments[k+1];break;}
            if(end==j) {order.push_back(static_cast<uint32_t>(wires.size()));parts.push_back(F::AxisPartClass_WIRE);wires.emplace_back(V(axis.points[j]*scale),V(axis.points[j+1]*scale));}
            else {
                Require(end<axis.points.size(),"Invalid swept-disk arc range");
                const auto a=axis.points[j]*scale,mid=axis.points[(j+end+1)/2]*scale,c=axis.points[end]*scale;
                const auto u=mid-a,v=c-a,w=glm::cross(u,v);const double denom=2*glm::dot(w,w);
                Require(denom>1e-24,"Collinear swept-disk arc");
                const auto center=a+(glm::dot(u,u)*glm::cross(v,w)+glm::dot(v,v)*glm::cross(w,u))/denom;
                const auto radial=glm::normalize(a-center),radialMid=glm::normalize(mid-center),radialEnd=glm::normalize(c-center);
                const auto normal=glm::normalize(glm::cross(radial,radialMid));
                const double angle=std::acos(std::clamp(glm::dot(radial,radialEnd),-1.,1.));
                order.push_back(static_cast<uint32_t>(curves.size()));parts.push_back(F::AxisPartClass_CIRCLE_CURVE);
                curves.emplace_back(float(angle),V(center),float(glm::length(a-center)),V(normal),V(radial));j=end-1;
            }
        }
        // Match upstream's manual backwards FlatBuffers struct-vector construction.
        std::reverse(wires.begin(),wires.end());std::reverse(curves.begin(),curves.end());
        const std::vector<Offset<F::WireSet>> wireSets;
        auto axis=F::CreateAxisDirect(b,&wires,&order,&parts,&wireSets,&curves);
        const std::vector<Offset<F::Axis>> axes{axis};const std::vector<double> radius{swept.profileRadius*scale.x};
        return F::CreateCircleExtrusionDirect(b,&radius,&axes);
    }
    void Add(uint32_t item,uint32_t category,const webifc::geometry::IfcPlacedGeometry& placed,webifc::geometry::IfcGeometry& geometry) {
        Require(geometry.numPoints>0 && geometry.numPoints<INT32_MAX,"Unsupported geometry size");
        Require(geometry.indexData.size()%3==0,"Invalid triangle count");
        glm::dmat4 transform=placed.transformation;
        const auto x=glm::normalize(glm::dvec3(transform[0])),y=glm::normalize(glm::dvec3(transform[1])),z=glm::cross(x,y);
        Require(std::abs(glm::dot(x,y))<1e-6,"Sheared IFC instances are not supported");
        const glm::dvec3 scale(glm::length(glm::dvec3(transform[0])),glm::length(glm::dvec3(transform[1])),glm::dot(z,glm::dvec3(transform[2])));
        Require(std::isfinite(scale.x) && std::isfinite(scale.y) && std::isfinite(scale.z) && std::abs(scale.x*scale.y*scale.z)>1e-20,"Singular IFC placement");
        transform[0]=glm::dvec4(x,0); transform[1]=glm::dvec4(y,0); transform[2]=glm::dvec4(z,0);
        // A mapped IFC geometry ID can yield different meshes after per-element void cuts.
        // Include actual processed geometry; source ID + scale alone aliases those results.
        uint64_t shapeHash=14695981039346656037ULL;
        auto hashBytes=[&](const void* data,size_t count) {
            const auto* bytes=static_cast<const unsigned char*>(data);
            for(size_t i=0;i<count;i++) {shapeHash^=bytes[i];shapeHash*=1099511628211ULL;}
        };
        hashBytes(geometry.vertexData.data(),geometry.vertexData.size()*sizeof(geometry.vertexData[0]));
        hashBytes(geometry.indexData.data(),geometry.indexData.size()*sizeof(geometry.indexData[0]));
        std::ostringstream cacheKey; cacheKey<<placed.geometryExpressID<<':'<<shapeHash<<':'<<geometry.vertexData.size()<<':'<<geometry.indexData.size()
            <<':'<<(category==S::IFCREINFORCINGBAR)<<':'<<std::setprecision(17)<<scale.x<<':'<<scale.y<<':'<<scale.z;
        uint32_t representation;
        auto found=geometryMap.find(cacheKey.str());
        if(std::getenv("FRAGMENTS_NATIVE_TRACE")) {
            double area=0;
            for(size_t i=0;i<geometry.indexData.size();i+=3) {
                const auto a=geometry.GetPoint(geometry.indexData[i])*scale,c=geometry.GetPoint(geometry.indexData[i+1])*scale,d=geometry.GetPoint(geometry.indexData[i+2])*scale;
                area+=glm::length(glm::cross(c-a,d-a))/2;
            }
            std::cerr<<"geometry="<<placed.geometryExpressID<<" area="<<std::setprecision(17)<<area<<" cacheHit="<<(found!=geometryMap.end())<<"\n";
        }
        if(found!=geometryMap.end()) representation=found->second;
        else {
            std::vector<F::FloatVector> points; points.reserve(geometry.numPoints);
            glm::dvec3 lo(1e100),hi(-1e100);
            for(uint32_t i=0;i<geometry.numPoints;i++) {
                const auto p=geometry.GetPoint(i)*scale;
                Require(std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z),"Non-finite geometry");
                lo=glm::min(lo,p); hi=glm::max(hi,p); points.push_back(V(p));
            }
            const auto swept=geometry.GetSweptDiskSolid();
            if(category==S::IFCREINFORCINGBAR && !swept.axis.empty()) {
                auto extrusion=Circle(swept,scale);
                representation=static_cast<uint32_t>(representations.size());
                representations.emplace_back(static_cast<uint32_t>(extrusions.size()),F::BoundingBox(V(lo),V(hi)),F::RepresentationClass_CIRCLE_EXTRUSION);
                extrusions.push_back(extrusion);geometryMap[cacheKey.str()]=representation;
            } else {
            const bool big=points.size()>65535;
            std::vector<Offset<F::ShellProfile>> profiles; std::vector<Offset<F::BigShellProfile>> bigProfiles;
            std::vector<uint16_t> faceIds;
            for(size_t i=0;i<geometry.indexData.size();i+=3) {
                std::vector<uint32_t> indices;
                for(size_t j=0;j<3;j++) { auto index=geometry.indexData[i+j]; Require(index<points.size(),"Geometry index out of bounds"); indices.push_back(index); }
                const auto a=geometry.GetPoint(indices[0]),c=geometry.GetPoint(indices[1]),d=geometry.GetPoint(indices[2]);
                if(glm::length(glm::cross(c-a,d-a))<1e-14) continue;
                if(big) bigProfiles.push_back(F::CreateBigShellProfileDirect(b,&indices));
                else { std::vector<uint16_t> small(indices.begin(),indices.end()); profiles.push_back(F::CreateShellProfileDirect(b,&small)); }
                faceIds.push_back(0); triangles++;
            }
            Require(!faceIds.empty(),"Geometry contains only degenerate triangles");
            const std::vector<Offset<F::ShellHole>> holes;
            const std::vector<Offset<F::BigShellHole>> bigHoles;
            auto shell=F::CreateShellDirect(b,&profiles,&holes,&points,&bigProfiles,&bigHoles,big?F::ShellType_BIG:F::ShellType_NONE,&faceIds);
            representation=static_cast<uint32_t>(representations.size());
            representations.emplace_back(static_cast<uint32_t>(shells.size()),F::BoundingBox(V(lo),V(hi)),F::RepresentationClass_SHELL);
            shells.push_back(shell); geometryMap[cacheKey.str()]=representation;
            }
        }
        auto color=placed.color;
        if(category==S::IFCSPACE && color.a==1) color.a=0.5;
        // FlatBuffers JS writes Uint8 by truncating the upstream n*255 value.
        auto byte=[](double c){return uint8_t(std::clamp(c*255,0.,255.));};
        const std::array<uint8_t,4> rgba{byte(color.r),byte(color.g),byte(color.b),byte(color.a)};
        if(!materialMap.contains(rgba)) { materialMap[rgba]=static_cast<uint32_t>(materials.size()); materials.emplace_back(rgba[0],rgba[1],rgba[2],rgba[3],F::RenderedFaces_ONE,F::Stroke_DEFAULT); }
        samples.emplace_back(item,materialMap.at(rgba),representation,static_cast<uint32_t>(transforms.size()));
        transforms.push_back(Transform(transform));
    }
    Offset<F::Meshes> Serialize(const glm::dmat4& matrix) {
        const auto coordinates=Transform(matrix);
        const std::vector<F::Transform> identity{Transform(glm::dmat4(1))};
        return F::CreateMeshesDirect(b,&coordinates,&items,&samples,&representations,&materials,&extrusions,&shells,&transforms,&identity);
    }
};
static std::vector<uint8_t> Convert(const std::filesystem::path& input) {
    std::ifstream stream(input,std::ios::binary); Require(bool(stream),"Cannot read IFC");
    std::string header; std::getline(stream,header); Require(header.find("ISO-10303-21;")!=std::string::npos,"Input is not IFC STEP");
    stream.clear(); stream.seekg(0); Progress(0.02);
    S::IfcSchemaManager schema; webifc::manager::LoaderSettings settings;
    settings.COORDINATE_TO_ORIGIN=true;
    Loader loader(settings.TAPE_SIZE,settings.MEMORY_LIMIT,settings.LINEWRITER_BUFFER,schema);
    loader.LoadFile([&](char* destination,size_t offset,size_t size){stream.clear();stream.seekg(offset);stream.read(destination,size);return static_cast<uint32_t>(stream.gcount());});
    Progress(0.10);
    Require(loader.GetMaxExpressId()<INT32_MAX,"IFC IDs exceed the supported signed relation-ID range");
    const auto headers=loader.GetHeaderLinesWithType(S::FILE_SCHEMA); Require(headers.size()==1,"Expected one IFC schema declaration");
    loader.MoveToHeaderLineArgument(headers[0],0); auto schemaValue=ReadValue(loader);
    Require(schemaValue.values.size()==1,"Expected one schema name"); auto schemaName=schemaValue.values[0].text;
    const auto sourceSchemaName=schemaName;
    if(schemaName.starts_with("IFC2X3")) schemaName="IFC2X3";
    else if(schemaName.starts_with("IFC4X")) schemaName="IFC4X3";
    Require(schemaName=="IFC4" || schemaName=="IFC2X3" || schemaName=="IFC4X3","Unsupported IFC schema");
    // Grids/civil layouts need separate curve export; fail explicitly until ported.
    Require(loader.GetExpressIDsWithType(S::IFCGRID).empty() && loader.GetExpressIDsWithType(S::IFCALIGNMENT).empty(),"Grid/alignment curve conversion is not implemented");
    webifc::geometry::IfcGeometryProcessor processor(loader,schema,settings.CIRCLE_SEGMENTS,true,settings.TOLERANCE_PLANE_INTERSECTION,
        settings.TOLERANCE_PLANE_DEVIATION,settings.TOLERANCE_BACK_DEVIATION_DISTANCE,settings.TOLERANCE_INSIDE_OUTSIDE_PERIMETER,
        settings.TOLERANCE_SCALAR_EQUALITY,settings.PLANE_REFIT_ITERATIONS,settings.BOOLEAN_UNION_THRESHOLD);
    Builder b; NativeMeshes meshes{b};
    std::vector<uint32_t> geometryIds;
    auto ids=loader.GetAllLines(); std::sort(ids.begin(),ids.end());
    size_t visited=0;
    for(auto id:ids) {
        if((visited++ % 128)==0) Progress(0.10+0.65*double(visited)/std::max<size_t>(1,ids.size()));
        const auto type=loader.GetLineType(id); if(!GeometryClasses.contains(type)) continue;
        auto mesh=processor.GetFlatMesh(id); if(mesh.geometries.empty()) {processor.Clear();continue;}
        geometryIds.push_back(id); meshes.items.push_back(0);
        for(const auto& placed:mesh.geometries) {
            if(std::getenv("FRAGMENTS_NATIVE_TRACE")) std::cerr<<"element="<<id<<" ";
            auto& geometry=processor.GetGeometry(placed.geometryExpressID); if(geometry.indexData.empty()) continue;
            meshes.Add(static_cast<uint32_t>(geometryIds.size()-1),type,placed,geometry);
        }
        // Match StreamMeshes ownership: geometry cache is scoped to one IFC element.
        processor.Clear();
    }
    Progress(0.76);
    webifc::cache::IfcCache cache(loader);
    IfcData data{loader,schema,schemaName,sourceSchemaName}; data.Process(geometryIds,cache.GetLinearScalingFactor());
    Require(!data.items.empty(),"IFC contains no entities supported by the pinned conversion profile");
    Progress(0.90);
    auto mesh=meshes.Serialize(processor.GetCoordinationMatrix()); auto model=data.Serialize(b,mesh);
    F::FinishModelBuffer(b,model);
    flatbuffers::Verifier verifier(b.GetBufferPointer(),b.GetSize(),VerificationOptions()); Require(F::VerifyModelBuffer(verifier),"Strict 3.6.1 verification failed");
    std::cout<<"{\"native\":true,\"targetSchema\":\"3.6.1\",\"items\":"<<data.items.size()<<",\"samples\":"<<meshes.samples.size()
        <<",\"shells\":"<<meshes.shells.size()<<",\"circleExtrusions\":"<<meshes.extrusions.size()<<",\"triangles\":"<<meshes.triangles<<",\"bytes\":"<<b.GetSize()<<"}\n";
    return {b.GetBufferPointer(),b.GetBufferPointer()+b.GetSize()};
}
int wmain(int argc,wchar_t** argv) {
    std::ostream events(std::cout.rdbuf());
    const bool ipc=argc==5 && std::wstring(argv[1])==L"--input" && std::wstring(argv[3])==L"--output";
    if(ipc) { Protocol=&events; std::cout.rdbuf(std::cerr.rdbuf()); }
    std::filesystem::path pending,output,manifest;
    bool published=false,manifestPublished=false,pendingOwned=false;
    try {
        spdlog::set_default_logger(spdlog::stderr_color_mt("native-ifc"));
        spdlog::set_level(spdlog::level::err);
        if(argc==3 && std::wstring(argv[1])==L"--verify") {
            std::ifstream file(std::filesystem::path(argv[2]),std::ios::binary); Require(bool(file),"Cannot read Fragments");
            std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(file)),{});
            flatbuffers::Verifier v(bytes.data(),bytes.size(),VerificationOptions()); Require(v.VerifyBuffer<F::Model>(nullptr),"Strict 3.6.1 verification failed");
            std::cout<<"{\"strictSchema361\":true}\n"; return 0;
        }
        Require(ipc || argc==3,"Usage: converter --input input.ifc --output output.frag | input.ifc output.frag | --verify raw.frag");
        const std::filesystem::path input(argv[ipc?2:1]); output=argv[ipc?4:2];
        manifest=output;manifest+=L".conversion.json";
        Require(!std::filesystem::exists(output) && (!ipc || !std::filesystem::exists(manifest)),"Output already exists");
        if(ipc) events<<"{\"protocolVersion\":1,\"type\":\"started\"}\n"<<std::flush;
        const auto bytes=Convert(input); Progress(0.95);
        pending=output; pending+=L".tmp-"+std::to_wstring(GetCurrentProcessId());
        WriteNew(pending,bytes.data(),bytes.size(),pendingOwned);
        Require(MoveFileW(pending.c_str(),output.c_str())!=FALSE,"Cannot publish Fragments output");published=true;pending.clear();pendingOwned=false;
        if(ipc) {
            const std::string json="{\"generator\":\"FragmentsUnreal/native-ifc-experimental\",\"version\":\"0.2.0\",\"targetSchema\":\"3.6.1\",\"dependencies\":{\"web-ifc\":\"0.0.77\"},\"raw\":true}\n";
            pending=manifest;pending+=L".tmp-"+std::to_wstring(GetCurrentProcessId());
            WriteNew(pending,json.data(),json.size(),pendingOwned);
            Require(MoveFileW(pending.c_str(),manifest.c_str())!=FALSE,"Cannot publish conversion manifest");manifestPublished=true;pending.clear();pendingOwned=false;
            Progress(1.0);events<<"{\"protocolVersion\":1,\"type\":\"completed\"}\n"<<std::flush;
        }
        return 0;
    } catch(const std::exception& e) {
        if(pendingOwned) DeleteFileW(pending.c_str());
        if(published) DeleteFileW(output.c_str());
        if(manifestPublished) DeleteFileW(manifest.c_str());
        std::cerr<<e.what()<<'\n';
        if(ipc) events<<"{\"protocolVersion\":1,\"type\":\"failed\",\"message\":"<<Quote(e.what())<<"}\n"<<std::flush;
        return 1;
    }
}
