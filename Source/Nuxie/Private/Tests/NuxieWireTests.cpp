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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxieWebFunnelWireTest, "Nuxie.WebFunnel.WireAndModels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxieWebFunnelWireTest::RunTest(const FString&) {
  auto ClaimObj = NuxieWire::Object(TEXT("{\"status\":\"redeemed\",\"outcome\":\"merged\",\"kind\":\"web_session_return\",\"isWebSessionReturn\":true,\"personId\":\"per_1\",\"verifiedEmail\":\"a@b.com\",\"stripeCustomerId\":\"cus_1\",\"entitlements\":{\"pro\":true,\"beta\":false},\"features\":{\"pro\":{\"active\":true,\"unlimited\":false,\"balance\":5,\"endsAtMs\":1800000000000}},\"customerProperties\":{\"plan\":\"yearly\",\"answers\":[\"sleep\",\"focus\"]},\"webContext\":{\"experienceId\":\"exp_1\",\"productId\":\"prod_1\",\"returnScreen\":\"welcome\",\"quizAnswers\":{\"goal\":{\"kind\":\"string\",\"value\":\"sleep\"},\"age\":{\"kind\":\"integer\",\"value\":\"32\"}},\"attribution\":{\"utm_source\":\"ig\"},\"values\":{\"plan\":{\"kind\":\"boolean\",\"value\":true}}},\"authoredExperienceId\":\"onboarding\",\"returnRoute\":\"/post-checkout\",\"returnParams\":{\"plan\":\"yearly\"},\"returnMode\":\"replace\",\"persistedState\":{\"step\":2,\"completed\":true},\"sessionId\":\"wss_123\",\"cancelled\":false}"));
  FNuxieWebClaimRedemptionResult Claim;
  TestTrue(TEXT("web claim redemption decodes"), NuxieWire::WebClaimRedemption(ClaimObj, Claim));
  TestEqual(TEXT("claim status preserved"), Claim.Status, FString(TEXT("redeemed")));
  TestEqual(TEXT("claim outcome preserved"), Claim.Outcome, FString(TEXT("merged")));
  TestEqual(TEXT("claim kind preserved"), Claim.Kind, FString(TEXT("web_session_return")));
  TestTrue(TEXT("web session return flag set"), Claim.bIsWebSessionReturn);
  TestTrue(TEXT("personId present"), Claim.bHasPersonId);
  TestEqual(TEXT("personId value"), Claim.PersonId, FString(TEXT("per_1")));
  TestTrue(TEXT("verifiedEmail present"), Claim.bHasVerifiedEmail);
  TestEqual(TEXT("verifiedEmail value"), Claim.VerifiedEmail, FString(TEXT("a@b.com")));
  TestTrue(TEXT("stripeCustomerId present"), Claim.bHasStripeCustomerId);
  TestEqual(TEXT("stripeCustomerId value"), Claim.StripeCustomerId, FString(TEXT("cus_1")));
  TestTrue(TEXT("pro entitlement true"), Claim.Entitlements.Contains(TEXT("pro")) && Claim.Entitlements[TEXT("pro")]);
  TestTrue(TEXT("beta entitlement false"), Claim.Entitlements.Contains(TEXT("beta")) && !Claim.Entitlements[TEXT("beta")]);
  TestTrue(TEXT("pro feature present"), Claim.Features.Contains(TEXT("pro")));
  TestTrue(TEXT("pro feature active"), Claim.Features[TEXT("pro")].bActive);
  TestTrue(TEXT("pro feature balance present"), Claim.Features[TEXT("pro")].bHasBalance);
  TestEqual(TEXT("pro feature balance"), Claim.Features[TEXT("pro")].Balance, int64(5));
  TestTrue(TEXT("pro feature endsAtMs present"), Claim.Features[TEXT("pro")].bHasEndsAt);
  TestEqual(TEXT("pro feature endsAtMs"), Claim.Features[TEXT("pro")].EndsAtMs, int64(1800000000000LL));
  auto CustProps = NuxieWire::Object(Claim.CustomerProperties.ToJson());
  TestTrue(TEXT("customerProperties preserved"), CustProps && CustProps->GetStringField(TEXT("plan")) == TEXT("yearly"));
  TestTrue(TEXT("webContext present"), Claim.bHasWebContext);
  TestEqual(TEXT("webContext experienceId"), Claim.WebContext.ExperienceId, FString(TEXT("exp_1")));
  TestEqual(TEXT("webContext productId"), Claim.WebContext.ProductId, FString(TEXT("prod_1")));
  TestEqual(TEXT("webContext returnScreen"), Claim.WebContext.ReturnScreen, FString(TEXT("welcome")));
  TestEqual(TEXT("webContext quizAnswers goal"), Claim.WebContext.QuizAnswers[TEXT("goal")].String, FString(TEXT("sleep")));
  TestEqual(TEXT("webContext quizAnswers age"), Claim.WebContext.QuizAnswers[TEXT("age")].Integer, int64(32));
  TestEqual(TEXT("webContext attribution"), Claim.WebContext.Attribution[TEXT("utm_source")], FString(TEXT("ig")));
  TestTrue(TEXT("webContext values plan"), Claim.WebContext.Values[TEXT("plan")].Boolean);
  TestTrue(TEXT("authoredExperienceId present"), Claim.bHasAuthoredExperienceId);
  TestEqual(TEXT("authoredExperienceId value"), Claim.AuthoredExperienceId, FString(TEXT("onboarding")));
  TestTrue(TEXT("returnRoute present"), Claim.bHasReturnRoute);
  TestEqual(TEXT("returnRoute value"), Claim.ReturnRoute, FString(TEXT("/post-checkout")));
  TestTrue(TEXT("returnParams present"), Claim.bHasReturnParams);
  TestEqual(TEXT("returnParams plan"), Claim.ReturnParams[TEXT("plan")], FString(TEXT("yearly")));
  TestTrue(TEXT("returnMode present"), Claim.bHasReturnMode);
  TestTrue(TEXT("returnMode replace"), Claim.ReturnMode == ENuxieWebReturnMode::Replace);
  TestTrue(TEXT("persistedState present"), Claim.bHasPersistedState);
  auto Persisted = NuxieWire::Object(Claim.PersistedState.ToJson());
  TestTrue(TEXT("persistedState completed"), Persisted && Persisted->GetBoolField(TEXT("completed")));
  TestTrue(TEXT("sessionId present"), Claim.bHasSessionId);
  TestEqual(TEXT("sessionId value"), Claim.SessionId, FString(TEXT("wss_123")));
  TestFalse(TEXT("cancelled false"), Claim.bCancelled);

  FNuxieWebSession Session;
  auto SessionObj = NuxieWire::Object(TEXT("{\"sessionId\":\"wss_9\",\"sessionUrl\":\"https://calm.nuxie.app/s/tok\",\"expiresAtMs\":1800000000000,\"precreatedStripeSessionId\":\"cs_test_123\"}"));
  TestTrue(TEXT("web session decodes"), NuxieWire::WebSession(SessionObj, Session));
  TestEqual(TEXT("sessionId"), Session.SessionId, FString(TEXT("wss_9")));
  TestEqual(TEXT("sessionUrl"), Session.SessionUrl, FString(TEXT("https://calm.nuxie.app/s/tok")));
  TestEqual(TEXT("expiresAtMs"), Session.ExpiresAtMs, int64(1800000000000LL));
  TestTrue(TEXT("precreatedStripeSessionId present"), Session.bHasPrecreatedStripeSessionId);
  TestEqual(TEXT("precreatedStripeSessionId value"), Session.PrecreatedStripeSessionId, FString(TEXT("cs_test_123")));

  FNuxieWebSessionStatus SessionStatus;
  auto StatusObj = NuxieWire::Object(TEXT("{\"sessionId\":\"wss_9\",\"status\":\"completed\",\"authoredExperienceId\":\"onboarding\",\"targetRoute\":\"checkout\",\"returnRoute\":\"/done\",\"returnParams\":{\"tier\":\"pro\"},\"returnMode\":\"go\",\"persistedState\":{\"paid\":true},\"claimToken\":\"tok_abc\",\"completedAtMs\":1799999999000,\"expiresAtMs\":1800000000000}"));
  TestTrue(TEXT("web session status decodes"), NuxieWire::WebSessionStatus(StatusObj, SessionStatus));
  TestEqual(TEXT("status sessionId"), SessionStatus.SessionId, FString(TEXT("wss_9")));
  TestTrue(TEXT("status lifecycle completed"), SessionStatus.Status == ENuxieWebSessionLifecycleStatus::Completed);
  TestTrue(TEXT("status authoredExperienceId"), SessionStatus.bHasAuthoredExperienceId && SessionStatus.AuthoredExperienceId == TEXT("onboarding"));
  TestTrue(TEXT("status targetRoute"), SessionStatus.bHasTargetRoute && SessionStatus.TargetRoute == TEXT("checkout"));
  TestTrue(TEXT("status returnRoute"), SessionStatus.bHasReturnRoute && SessionStatus.ReturnRoute == TEXT("/done"));
  TestTrue(TEXT("status returnParams"), SessionStatus.bHasReturnParams && SessionStatus.ReturnParams[TEXT("tier")] == TEXT("pro"));
  TestTrue(TEXT("status returnMode go"), SessionStatus.bHasReturnMode && SessionStatus.ReturnMode == ENuxieWebReturnMode::Go);
  TestTrue(TEXT("status persistedState"), SessionStatus.bHasPersistedState);
  TestTrue(TEXT("status claimToken"), SessionStatus.bHasClaimToken && SessionStatus.ClaimToken == TEXT("tok_abc"));
  TestTrue(TEXT("status completedAtMs"), SessionStatus.bHasCompletedAt && SessionStatus.CompletedAtMs == int64(1799999999000LL));
  TestEqual(TEXT("status expiresAtMs"), SessionStatus.ExpiresAtMs, int64(1800000000000LL));
  auto BadStatusObj = NuxieWire::Object(TEXT("{\"sessionId\":\"wss_9\",\"status\":\"bogus\",\"expiresAtMs\":1800000000000}"));
  TestFalse(TEXT("unknown web session lifecycle status rejected"), NuxieWire::WebSessionStatus(BadStatusObj, SessionStatus));

  TMap<FString, FNuxieScalar> ScreenState;
  FNuxieScalar StepScalar; StepScalar.Kind = ENuxieScalarKind::String; StepScalar.String = TEXT("offer");
  FNuxieScalar CountScalar; CountScalar.Kind = ENuxieScalarKind::Integer; CountScalar.Integer = 42;
  FNuxieScalar FlagScalar; FlagScalar.Kind = ENuxieScalarKind::Boolean; FlagScalar.Boolean = true;
  ScreenState.Add(TEXT("step"), StepScalar);
  ScreenState.Add(TEXT("count"), CountScalar);
  ScreenState.Add(TEXT("flag"), FlagScalar);
  NuxieWire::FObject Encoded;
  TestTrue(TEXT("scalars encode cleanly"), NuxieWire::EncodeScalars(ScreenState, Encoded));
  TMap<FString, FNuxieScalar> Decoded;
  TestTrue(TEXT("encoded scalars decode cleanly"), NuxieWire::Scalars(Encoded, Decoded));
  TestEqual(TEXT("step scalar round-trips"), Decoded[TEXT("step")].String, FString(TEXT("offer")));
  TestEqual(TEXT("count scalar round-trips"), Decoded[TEXT("count")].Integer, int64(42));
  TestTrue(TEXT("flag scalar round-trips"), Decoded[TEXT("flag")].Boolean);

  auto ErrObj = NuxieWire::Object(TEXT("{\"code\":\"claim_already_redeemed\",\"message\":\"Claim used\",\"isWebFunnelError\":true,\"statusCode\":409,\"manageUrl\":\"https://calm.nuxie.app/manage\",\"retryAfterMs\":2500,\"isRetryable\":false}"));
  FNuxieError WebErr = NuxieWire::NativeError(ErrObj);
  TestTrue(TEXT("web funnel error flag populated"), WebErr.bIsWebFunnelError);
  TestEqual(TEXT("native error code preserved"), WebErr.NativeCode, FString(TEXT("claim_already_redeemed")));
  TestTrue(TEXT("statusCode populated"), WebErr.bHasStatusCode);
  TestEqual(TEXT("statusCode value"), WebErr.StatusCode, 409);
  TestTrue(TEXT("manageUrl populated"), WebErr.bHasManageUrl);
  TestEqual(TEXT("manageUrl value"), WebErr.ManageUrl, FString(TEXT("https://calm.nuxie.app/manage")));
  TestTrue(TEXT("retryAfterMs populated"), WebErr.bHasRetryAfterMs);
  TestEqual(TEXT("retryAfterMs value"), WebErr.RetryAfterMs, int64(2500));
  TestFalse(TEXT("isRetryable false"), WebErr.bIsRetryable);
  return true;
}
#endif
