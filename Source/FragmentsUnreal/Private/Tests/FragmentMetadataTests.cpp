// Copyright 2026 Jairo Andres Basto Picott and Arkoun Merchant
#include "Misc/AutomationTest.h"
#include "Importer/FragmentModelWrapper.h"
#include "Importer/FragmentsImporter.h"
#include "Interfaces/IPluginManager.h"
#include "Utils/FragmentMetadata.h"
#include "Utils/FragmentTupleParser.h"

#include <vector>

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFragmentTupleParserTest,
	"FragmentsUnreal.Metadata.TupleParser",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFragmentTupleParserTest::RunTest(const FString& Parameters)
{
	using namespace UE::Fragments::Tuple;
	TArray<FString> Tokens;

	SplitTuple(TEXT("[\"Wall, Exterior\",\"Door\",1]"), Tokens);
	TestEqual(TEXT("comma inside quotes stays one value"), Tokens.Num(), 3);
	if (Tokens.Num() == 3)
	{
		TestEqual(TEXT("quoted comma value"), Tokens[0], FString(TEXT("Wall, Exterior")));
		TestEqual(TEXT("second token"), Tokens[1], FString(TEXT("Door")));
	}

	SplitTuple(TEXT("[\"a[b]\",\"c\",2]"), Tokens);
	TestEqual(TEXT("brackets inside quotes"), Tokens.Num() > 0 ? Tokens[0] : FString(), FString(TEXT("a[b]")));

	SplitTuple(TEXT("[\"Name\",[\"a\",\"b\"],3]"), Tokens);
	TestEqual(TEXT("nested array is one value"), Tokens.Num() > 1 ? Tokens[1] : FString(), FString(TEXT("[\"a\",\"b\"]")));

	SplitTuple(TEXT("[\"a\\\"b\",\"c\\\\d\",4]"), Tokens);
	TestEqual(TEXT("escaped quote"), Tokens.Num() > 0 ? Tokens[0] : FString(), FString(TEXT("a\"b")));
	TestEqual(TEXT("escaped slash"), Tokens.Num() > 1 ? Tokens[1] : FString(), FString(TEXT("c\\d")));

	SplitTuple(TEXT("[null,5]"), Tokens);
	TestEqual(TEXT("bare null is empty"), Tokens.Num() > 0 ? Tokens[0] : FString(TEXT("x")), FString());

	SplitTuple(TEXT("[\"\\u00e9\",6]"), Tokens);
	TestEqual(TEXT("unicode escape"), Tokens.Num() > 0 ? Tokens[0] : FString(), FString(TEXT("é")));

	SplitTuple(TEXT("[12.5]"), Tokens);
	TestEqual(TEXT("bare number"), Tokens.Num() > 0 ? Tokens[0] : FString(), FString(TEXT("12.5")));

	SplitTuple(TEXT("[\"\"]"), Tokens);
	TestEqual(TEXT("empty string"), Tokens.Num(), 1);
	if (Tokens.Num() == 1)
	{
		TestTrue(TEXT("empty string value"), Tokens[0].IsEmpty());
	}

	SplitTuple(TEXT("[\"unterminated"), Tokens);
	TestEqual(TEXT("unterminated string is kept"), Tokens.Num() > 0 ? Tokens[0] : FString(), FString(TEXT("unterminated")));

	FString Huge = TEXT("[");
	Huge.Reserve(MaxTupleBytes + 8);
	while (Huge.Len() <= MaxTupleBytes)
	{
		Huge.AppendChar(TEXT('1'));
	}
	Huge.AppendChar(TEXT(']'));
	SplitTuple(Huge, Tokens);
	TestEqual(TEXT("tuple over the size limit yields nothing"), Tokens.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFragmentPropertyValueTest,
	"FragmentsUnreal.Metadata.PropertyValue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFragmentPropertyValueTest::RunTest(const FString& Parameters)
{
	auto Row = [](const TCHAR* Key, const TCHAR* Value)
	{
		return FItemAttribute(Key, Value, FString(), 0);
	};
	auto PickedValue = [](const TArray<FItemAttribute>& Attributes)
	{
		const FItemAttribute* Picked = UE::Fragments::Metadata::FindPropertyValue(Attributes);
		return Picked ? Picked->Value : FString(TEXT("<none>"));
	};

	// Ifc4_SampleHouse door 10993, BaseQuantities: the description is stored before the value.
	TestEqual(TEXT("quantity skips its description"),
		PickedValue({ Row(TEXT("Name"), TEXT("Area")), Row(TEXT("Description"), TEXT("area measured in geometry")), Row(TEXT("AreaValue"), TEXT("4.9462127188431")) }),
		FString(TEXT("4.9462127188431")));
	TestEqual(TEXT("empty description is skipped"),
		PickedValue({ Row(TEXT("Name"), TEXT("Height")), Row(TEXT("Description"), TEXT("")), Row(TEXT("LengthValue"), TEXT("2110")) }),
		FString(TEXT("2110")));
	TestEqual(TEXT("property skips its description"),
		PickedValue({ Row(TEXT("Name"), TEXT("IsExternal")), Row(TEXT("Description"), TEXT("note")), Row(TEXT("NominalValue"), TEXT("true")) }),
		FString(TEXT("true")));
	TestEqual(TEXT("value before name"),
		PickedValue({ Row(TEXT("NominalValue"), TEXT("x")), Row(TEXT("Name"), TEXT("n")) }),
		FString(TEXT("x")));
	TestEqual(TEXT("enumerated value"),
		PickedValue({ Row(TEXT("Name"), TEXT("Status")), Row(TEXT("EnumerationValues"), TEXT("[\"NEW\"]")) }),
		FString(TEXT("[\"NEW\"]")));
	TestEqual(TEXT("unknown value attribute falls back to position"),
		PickedValue({ Row(TEXT("Name"), TEXT("Curve")), Row(TEXT("Description"), TEXT("d")), Row(TEXT("Expression"), TEXT("f(x)")) }),
		FString(TEXT("f(x)")));
	TestEqual(TEXT("description alone is not a value"),
		PickedValue({ Row(TEXT("Name"), TEXT("Empty")), Row(TEXT("Description"), TEXT("d")), Row(TEXT("Unit"), TEXT("mm")) }),
		FString(TEXT("<none>")));

	// Newer files name the IFC type, older ones store a numeric code.
	flatbuffers::FlatBufferBuilder Builder;
	TArray<flatbuffers::Offset<flatbuffers::String>> Tuples;
	Tuples.Add(Builder.CreateString("[\"Name\",\"Door\",\"IFCLABEL\"]"));
	Tuples.Add(Builder.CreateString("[\"Height\",2110,3258342251]"));
	Builder.Finish(CreateAttribute(Builder, Builder.CreateVector(Tuples.GetData(), static_cast<size_t>(Tuples.Num()))));
	const TArray<FItemAttribute> Parsed = UFragmentsUtils::ParseItemAttribute(flatbuffers::GetRoot<Attribute>(Builder.GetBufferPointer()));
	if (TestEqual(TEXT("both tuples parse"), Parsed.Num(), 2))
	{
		TestEqual(TEXT("text type is kept"), Parsed[0].ValueType, FString(TEXT("IFCLABEL")));
		TestEqual(TEXT("text type has no code"), Parsed[0].TypeHash, static_cast<int64>(0));
		TestEqual(TEXT("numeric type code is kept"), Parsed[1].TypeHash, static_cast<int64>(3258342251LL));
		TestTrue(TEXT("numeric type has no name"), Parsed[1].ValueType.IsEmpty());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFragmentRelationLookupTest,
	"FragmentsUnreal.Metadata.RelationLookup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFragmentRelationLookupTest::RunTest(const FString& Parameters)
{
	auto MakeModel = [](const TArray<int32>& Owners, int32 RelationCount)
	{
		flatbuffers::FlatBufferBuilder Builder;
		const ::Transform Coordinates;
		const auto EmptyIds = Builder.CreateVector(std::vector<uint32>{});
		const auto EmptyStrings = Builder.CreateVector(std::vector<flatbuffers::Offset<flatbuffers::String>>{});
		const auto EmptyTransforms = Builder.CreateVectorOfStructs<::Transform>(nullptr, 0);
		const auto Meshes = CreateMeshes(Builder, &Coordinates, EmptyIds,
			Builder.CreateVectorOfStructs<::Sample>(nullptr, 0),
			Builder.CreateVectorOfStructs<::Representation>(nullptr, 0),
			Builder.CreateVectorOfStructs<::Material>(nullptr, 0),
			Builder.CreateVector(std::vector<flatbuffers::Offset<::CircleExtrusion>>{}),
			Builder.CreateVector(std::vector<flatbuffers::Offset<::Shell>>{}),
			EmptyTransforms, EmptyTransforms);

		const auto Relation = CreateRelation(Builder, EmptyStrings);
		TArray<flatbuffers::Offset<::Relation>> Relations;
		Relations.Init(Relation, RelationCount);
		const auto RelationVector = Builder.CreateVector(Relations.GetData(), static_cast<size_t>(Relations.Num()));
		const auto OwnerVector = Builder.CreateVector(Owners.GetData(), static_cast<size_t>(Owners.Num()));
		const auto Guid = Builder.CreateString("relation-lookup-test");
		Builder.Finish(CreateModel(Builder, 0, EmptyStrings, EmptyIds, 0, EmptyIds, EmptyStrings, Meshes,
			0, RelationVector, OwnerVector, Guid));
		return TArray<uint8>(Builder.GetBufferPointer(), static_cast<int32>(Builder.GetSize()));
	};

	using FRows = UFragmentModelWrapper::FRelationRows;
	UFragmentModelWrapper* Wrapper = NewObject<UFragmentModelWrapper>(GetTransientPackage());
	Wrapper->LoadModel(MakeModel({-1, 3, 3, 7, 9}, 4));
	TestNotNull(TEXT("sorted model loads"), Wrapper->GetParsedModel());
	TestTrue(TEXT("sorted duplicate owners keep both rows"), Wrapper->FindRelationRows(3) == FRows{1, 2});
	TestTrue(TEXT("last paired row is found"), Wrapper->FindRelationRows(7) == FRows{3});
	TestTrue(TEXT("missing owner has no rows"), Wrapper->FindRelationRows(5).IsEmpty());
	TestTrue(TEXT("unpaired owner has no rows"), Wrapper->FindRelationRows(9).IsEmpty());
	TestTrue(TEXT("negative owner has no rows"), Wrapper->FindRelationRows(-1).IsEmpty());
	TestTrue(TEXT("64-bit local id does not wrap"), Wrapper->FindRelationRows((1LL << 32) + 3).IsEmpty());

	Wrapper->LoadModel(MakeModel({7, 3, -1, 3}, 5));
	TestNotNull(TEXT("unsorted model loads"), Wrapper->GetParsedModel());
	TestTrue(TEXT("unsorted duplicate owners keep file order"), Wrapper->FindRelationRows(3) == FRows{1, 3});
	TestTrue(TEXT("model reload rebuilds the lookup"), Wrapper->FindRelationRows(7) == FRows{0});
	TestTrue(TEXT("unsorted lookup ignores negative owners"), Wrapper->FindRelationRows(-1).IsEmpty());

	Wrapper->LoadModel(MakeModel({4}, 1));
	TestTrue(TEXT("model reload clears the fallback"), Wrapper->FindRelationRows(3).IsEmpty());
	TestTrue(TEXT("single sorted owner is found"), Wrapper->FindRelationRows(4) == FRows{0});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FFragmentPropertyWalkTest,
	"FragmentsUnreal.Metadata.PropertyWalk",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFragmentPropertyWalkTest::RunTest(const FString& Parameters)
{
	const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("FragmentsUnreal"));
	const FString Path = Plugin.IsValid()
		? FPaths::Combine(Plugin->GetContentDir(), TEXT("Resources"), TEXT("small_test.frag"))
		: FString();
	TArray<uint8> Sample;
	FString Error;
	if (!TestTrue(TEXT("sample inflates"), UFragmentsImporter::ReadAndInflate(Path, Sample, Error)))
	{
		return false;
	}

	UFragmentModelWrapper* Wrapper = NewObject<UFragmentModelWrapper>(GetTransientPackage());
	Wrapper->AddToRoot();
	Wrapper->LoadModel(MoveTemp(Sample));

	const int64 WallId = 186;
	const TArray<FItemAttribute> Direct = [&]()
	{
		const Model* Parsed = Wrapper->GetParsedModel();
		const int64 Index = Wrapper->GetFlatIndexForLocalId(WallId);
		if (!Parsed || !Parsed->attributes() || Index == INDEX_NONE)
		{
			return TArray<FItemAttribute>();
		}
		return UFragmentsUtils::ParseItemAttribute(Parsed->attributes()->Get(static_cast<flatbuffers::uoffset_t>(Index)));
	}();
	const FItemAttribute* NameAttribute = Direct.FindByPredicate([](const FItemAttribute& Attribute)
	{
		return Attribute.Key.Equals(TEXT("Name"), ESearchCase::IgnoreCase);
	});
	TestTrue(TEXT("type code uses 64 bits"), NameAttribute && NameAttribute->TypeHash == 3258342251LL);

	const UE::Fragments::Metadata::FGatheredElement Wall = UE::Fragments::Metadata::Gather(Wrapper, WallId);
	auto FindSet = [&Wall](const TCHAR* SetName) -> const FFragmentPropertySetGroup*
	{
		return Wall.Sets.FindByPredicate([SetName](const FFragmentPropertySetGroup& Set)
		{
			return Set.Name.Equals(SetName, ESearchCase::IgnoreCase);
		});
	};

	const FFragmentPropertySetGroup* TakeOff = FindSet(TEXT("Pset_QuantityTakeOff"));
	TestTrue(TEXT("quantity takeoff set"), TakeOff != nullptr);
	if (TakeOff)
	{
		const FItemAttribute* Reference = TakeOff->Rows.FindByPredicate([](const FItemAttribute& Row)
		{
			return Row.Key.Equals(TEXT("Reference"), ESearchCase::IgnoreCase);
		});
		TestTrue(TEXT("reference value"), Reference && Reference->Value.Contains(TEXT("yeso")));
	}
	TestNotNull(TEXT("wall common set"), FindSet(TEXT("Pset_WallCommon")));
	TestNotNull(TEXT("reinforcement set"), FindSet(TEXT("Pset_ReinforcementBarPitchOfWall")));

	bool bSawLayerThickness = false;
	for (const FFragmentPropertySetGroup& Set : Wall.Sets)
	{
		for (const FItemAttribute& Row : Set.Rows)
		{
			if (Row.Key.Equals(TEXT("LayerThickness"), ESearchCase::IgnoreCase))
			{
				bSawLayerThickness = true;
			}
		}
	}
	TestFalse(TEXT("material layers are not property rows"), bSawLayerThickness);

	const FFragmentMaterialInfo* Brick = Wall.Materials.FindByPredicate([](const FFragmentMaterialInfo& Material)
	{
		return Material.Name.Contains(TEXT("Ladrillo"));
	});
	TestTrue(TEXT("brick layer"), Brick && FMath::IsNearlyEqual(Brick->Thickness, 0.07f, 0.001f));
	if (Brick)
	{
		TestTrue(TEXT("layer set name"), Brick->LayerSetName.Contains(TEXT("Partición")));
	}
	TestEqual(TEXT("three layers"), Wall.Materials.Num(), 3);

	Wrapper->RemoveFromRoot();
	return true;
}

#endif
