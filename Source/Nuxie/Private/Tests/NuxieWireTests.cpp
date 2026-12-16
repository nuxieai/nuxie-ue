#include "Misc/AutomationTest.h"
#include <limits>
#if WITH_DEV_AUTOMATION_TESTS
#include "NuxieWire.h"
#include "NuxieBlueprintLibrary.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxieWireContract, "Nuxie.Contract.ValuesAndReceipts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxieWireContract::RunTest(const FString&) {
  for (const TCHAR* Name : { TEXT("appAction"), TEXT("purchase"), TEXT("restore"), TEXT("features") }) {
    auto Event = NuxieWire::Object(TEXT("{\"session\":\"current\",\"identityGeneration\":\"2\"}"));
    Event->SetStringField(TEXT("name"), Name);
    TestTrue(TEXT("current customer event admitted"), NuxieWire::EventMatchesIdentity(Event, TEXT("current"), TEXT("2"), false));
    TestFalse(TEXT("queued old customer event rejected after identify"), NuxieWire::EventMatchesIdentity(Event, TEXT("current"), TEXT("3"), false));
    TestFalse(TEXT("event rejected while identity is changing"), NuxieWire::EventMatchesIdentity(Event, TEXT("current"), TEXT("2"), true));
    TestFalse(TEXT("event rejected from old game session"), NuxieWire::EventMatchesIdentity(Event, TEXT("replacement"), TEXT("2"), false));
    Event->RemoveField(TEXT("identityGeneration"));
    TestFalse(TEXT("missing provenance fails closed"), NuxieWire::EventMatchesIdentity(Event, TEXT("current"), TEXT("2"), false));
  }
  FNuxieProperties Properties; FString Error;
  TestTrue(TEXT("nested portable values"), FNuxieProperties::TryParse(TEXT("{\"name\":\"🎮 café\",\"items\":[true,null,{\"n\":9007199254740991}]}"), Properties, Error));
  const FString Before = Properties.ToJson();
  TestFalse(TEXT("reject out of range integer"), FNuxieProperties::TryParse(TEXT("{\"n\":9007199254740992}"), Properties, Error));
  TestEqual(TEXT("failed parse preserves value"), Properties.ToJson(), Before);
  TestFalse(TEXT("root must be object"), FNuxieProperties::TryParse(TEXT("[]"), Properties, Error));
  FNuxieJsonValue Number;
  TestFalse(TEXT("reject infinity"), UNuxieBlueprintLibrary::NumberValue(std::numeric_limits<double>::infinity(), Number, Error));
  TestTrue(TEXT("typed integer maximum accepted"), Properties.WithInteger(TEXT("count"), 9007199254740991LL, Error));
  const FString TypedBefore = Properties.ToJson();
  TestFalse(TEXT("integer bounds checked before double conversion"), Properties.WithInteger(TEXT("count"), MAX_int64, Error));
  TestEqual(TEXT("failed builder preserves properties"), Properties.ToJson(), TypedBefore);
  TestTrue(TEXT("typed string escapes JSON"), Properties.WithString(TEXT("quoted"), TEXT("a\"b"), Error));
  TestEqual(TEXT("typed string round trips"), NuxieWire::Object(Properties.ToJson())->GetStringField(TEXT("quoted")), FString(TEXT("a\"b")));
  TestTrue(TEXT("typed boolean"), Properties.WithBool(TEXT("enabled"), true, Error));
  TestTrue(TEXT("typed null"), Properties.WithNull(TEXT("empty"), Error));
  TArray<FNuxieJsonValue> Items = { UNuxieBlueprintLibrary::StringValue(TEXT("value")), UNuxieBlueprintLibrary::NullValue() };
  TestTrue(TEXT("typed scalar array"), Properties.WithArray(TEXT("items"), Items, Error));
  auto Built = NuxieWire::Object(Properties.ToJson());
  TestTrue(TEXT("boolean round trips"), Built && Built->GetBoolField(TEXT("enabled")));
  TestTrue(TEXT("null round trips"), Built && Built->GetField<EJson::Null>(TEXT("empty"))->IsNull());
  TestEqual(TEXT("array contains both values"), Built->GetArrayField(TEXT("items")).Num(), 2);
  FNuxieJsonValue Parsed;
  TestFalse(TEXT("multiple root values rejected"), FNuxieJsonValue::TryParse(TEXT("1,2"), Parsed, Error));
  auto AccessObject = NuxieWire::Object(TEXT("{\"featureId\":\"coins\",\"allowed\":false,\"isMetered\":true,\"unlimited\":false,\"balance\":0,\"endsAtMs\":null,\"staleAtMs\":1700000000000}"));
  FNuxieFeatureAccess Access;
  TestTrue(TEXT("zero access decodes"), NuxieWire::Access(AccessObject, Access));
  TestEqual(TEXT("feature id preserved"), Access.FeatureId, FString(TEXT("coins")));
  TestTrue(TEXT("metered flag preserved"), Access.bIsMetered);
  TestTrue(TEXT("zero is present"), Access.bHasBalance);
  TestEqual(TEXT("zero integer balance"), Access.Balance, int64(0));
  TestFalse(TEXT("zero is not unlimited"), Access.bUnlimited);
  TestFalse(TEXT("null endsAtMs is absent"), Access.bHasEndsAt);
  TestTrue(TEXT("staleAtMs is present"), Access.bHasStaleAt);
  TestEqual(TEXT("staleAtMs preserved"), Access.StaleAtMs, int64(1700000000000LL));
  auto SpendObject = NuxieWire::Object(TEXT("{\"featureId\":\"coins\",\"operation\":\"saved\",\"amount\":1,\"spent\":true,\"reason\":null,\"balance\":0,\"unlimited\":false}"));
  FNuxieSpendResult Spend;
  TestTrue(TEXT("authoritative spend result decodes"), NuxieWire::SpendResult(SpendObject, Spend));
  TestTrue(TEXT("spent last unit stays spent"), Spend.bSpent);
  TestFalse(TEXT("null reason is absent"), Spend.bHasReason);
  TestEqual(TEXT("remaining balance zero"), Spend.Balance, int64(0));
  SpendObject->SetNumberField(TEXT("amount"), 1.5);
  TestFalse(TEXT("fractional spend amount rejected"), NuxieWire::SpendResult(SpendObject, Spend));
  FNuxieFeatureCollection Collection;
  TestTrue(TEXT("feature collection decodes"), NuxieWire::FeatureCollection(NuxieWire::Object(TEXT("{\"all\":{\"coins\":{\"featureId\":\"coins\",\"allowed\":true,\"isMetered\":true,\"unlimited\":false,\"balance\":5,\"endsAtMs\":null,\"staleAtMs\":null}}}")), Collection));
  TestEqual(TEXT("collection contains coins"), Collection.All.Num(), 1);
  FNuxieFeatureSnapshot Snapshot;
  TestTrue(TEXT("full unsigned generation preserved"), NuxieWire::Snapshot(NuxieWire::Object(TEXT("{\"identityGeneration\":\"18446744073709551615\",\"revision\":\"9007199254740993\",\"state\":\"unknown\",\"all\":{}}")), Snapshot));
  TestEqual(TEXT("revision is exact"), Snapshot.Revision, FString(TEXT("9007199254740993")));
  TestTrue(TEXT("unknown is explicit"), Snapshot.Kind == ENuxieFeatureStateKind::Unknown);
  TMap<FString, FNuxieScalar> Scalars;
  TestTrue(TEXT("native signed limits decode without doubles"), NuxieWire::Scalars(NuxieWire::Object(TEXT("{\"minimum\":{\"kind\":\"integer\",\"value\":\"-9223372036854775808\"},\"maximum\":{\"kind\":\"integer\",\"value\":\"9223372036854775807\"}}")), Scalars));
  TestEqual(TEXT("minimum exact"), Scalars[TEXT("minimum")].Integer, MIN_int64);
  TestEqual(TEXT("maximum exact"), Scalars[TEXT("maximum")].Integer, MAX_int64);
  FNuxieStoreProduct Product;
  auto ProductObject = NuxieWire::Object(TEXT("{\"platform\":\"android\",\"productId\":\"logical\",\"storeProductId\":\"store\",\"placementId\":null,\"offerId\":null,\"displayPrice\":\"\",\"pricingPhases\":[]}"));
  TestTrue(TEXT("selected product with null placement decodes"), NuxieWire::Product(ProductObject, Product));
  TestFalse(TEXT("null placement is absent"), Product.bHasPlacementId);
  TestFalse(TEXT("null offer is absent"), Product.bHasOfferId);
  TestTrue(TEXT("empty display price remains present"), Product.bHasDisplayPrice);
  TestTrue(TEXT("empty phases remain present"), Product.bHasPricingPhases);
  ProductObject->SetStringField(TEXT("pricingPhases"), TEXT("invalid"));
  TestFalse(TEXT("malformed selected offer is rejected"), NuxieWire::Product(ProductObject, Product));
  return true;
}
#endif
