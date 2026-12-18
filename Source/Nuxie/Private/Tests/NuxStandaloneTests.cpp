#include "Misc/AutomationTest.h"
#include "Misc/DateTime.h"
#include <limits>
#if WITH_DEV_AUTOMATION_TESTS
#include "NuxSubsystem.h"
#include "NuxBlueprintLibrary.h"
#include "NuxieSession.h"
#include "NuxieTransportRouter.h"
#include "NuxieWire.h"
#include "Engine/GameInstance.h"
#include "UObject/StrongObjectPtr.h"

namespace {
struct FStandaloneFixture
{
  TArray<FString> Incoming;
  TArray<TPair<FString, TSharedPtr<FJsonObject>>> Calls;
  int32 BridgeVersion = 1;

  void ReplyOk(const FString& Id)
  {
    auto Obj = MakeShared<FJsonObject>();
    Obj->SetStringField(TEXT("requestId"), Id);
    Obj->SetField(TEXT("result"), MakeShared<FJsonValueNull>());
    Incoming.Add(NuxieWire::Json(Obj));
  }

  void EmitStandalone(const FString& Name, const TSharedPtr<FJsonObject>& Payload)
  {
    auto Obj = MakeShared<FJsonObject>();
    Obj->SetBoolField(TEXT("standalone"), true);
    Obj->SetStringField(TEXT("name"), Name);
    Obj->SetObjectField(TEXT("payload"), Payload);
    Incoming.Add(NuxieWire::Json(Obj));
  }

  void EmitRaw(const FString& RawEnvelopeJson)
  {
    Incoming.Add(RawEnvelopeJson);
  }

  void Accept(const FString& RequestJson)
  {
    auto Env = NuxieWire::Object(RequestJson);
    const FString Id = Env->GetStringField(TEXT("requestId"));
    const FString Method = Env->GetStringField(TEXT("method"));
    auto Args = Env->GetObjectField(TEXT("arguments"));
    Calls.Add(TPair<FString, TSharedPtr<FJsonObject>>(Method, Args));
    ReplyOk(Id);
  }
};

class FStandaloneFixtureTransport : public INuxieNativeTransport
{
  TSharedRef<FStandaloneFixture> Fixture;
public:
  explicit FStandaloneFixtureTransport(TSharedRef<FStandaloneFixture> InFixture) : Fixture(InFixture) {}
  int32 ContractVersion() override { return Fixture->BridgeVersion; }
  bool Submit(const FString& Request) override { Fixture->Accept(Request); return true; }
  bool Poll(FString& Message) override
  {
    if (Fixture->Incoming.IsEmpty()) return false;
    Message = Fixture->Incoming[0];
    Fixture->Incoming.RemoveAt(0);
    return true;
  }
};

class FStandaloneLifecycleCommand : public IAutomationLatentCommand
{
  FAutomationTestBase* Test;
  TSharedRef<FStandaloneFixture> Fixture = MakeShared<FStandaloneFixture>();
  TStrongObjectPtr<UGameInstance> Instance{NewObject<UGameInstance>()};
  TStrongObjectPtr<UNuxSubsystem> Nux;
  TStrongObjectPtr<UNuxPresentationHandle> Handle;
  int32 Phase = 0;
  bool bPreloaded = false;
  bool bBadTrustRejected = false;
  bool bInlineRejected = false;
  bool bPresented = false;
  bool bExternHandled = false;
  bool bShutdownRejected = false;
  bool bBadBridgeRejected = false;
  double Started = FPlatformTime::Seconds();

public:
  explicit FStandaloneLifecycleCommand(FAutomationTestBase* InTest) : Test(InTest) {}

  bool Update() override
  {
    if (FPlatformTime::Seconds() - Started > 30.0)
    {
      Test->AddError(TEXT("Standalone Nux lifecycle test timed out."));
      if (Nux.IsValid()) Nux->Deinitialize();
      FNuxieTransportRouter::SetTestTransport({});
      return true;
    }

    if (Phase == 0)
    {
      FNuxieTransportRouter::SetTestTransport([State = Fixture]() {
        return MakeUnique<FStandaloneFixtureTransport>(State);
      });
      Instance->Init();
      Nux.Reset(Instance->GetSubsystem<UNuxSubsystem>());
      Test->TestNotNull(TEXT("standalone subsystem available without cloud configure"), Nux.Get());

      FNuxSource BadTrustSource = FNuxSource::AppBundle(TEXT("welcome"));
      BadTrustSource.Trust = FNuxTrustPolicy::Signed({FNuxPublicKey{TEXT("nuxpk1_abc"), TEXT("k1")}}, TEXT("com.example.welcome"));
      Nux->Preload(BadTrustSource, FNuxieCompletion::CreateLambda([this](const FNuxieResult& Res) {
        Test->TestFalse(TEXT("app_bundle with signed trust rejected"), Res.IsSuccess());
        if (!Res.IsSuccess())
        {
          Test->TestEqual(TEXT("app_bundle trust error code"), Res.GetError().NativeCode, FString(TEXT("invalidTrustPolicy")));
        }
        bBadTrustRejected = true;
      }));

      Nux->Preload(FNuxSource::AppBundle(TEXT("welcome")), FNuxieCompletion::CreateLambda([this](const FNuxieResult& Res) {
        Test->TestTrue(TEXT("zero-cloud preload succeeds"), Res.IsSuccess());
        bPreloaded = true;
      }));
      Phase = 1;
      return false;
    }

    if (Phase == 1 && bPreloaded && bBadTrustRejected)
    {
      Test->TestEqual(TEXT("preload dispatched"), Fixture->Calls[0].Key, FString(TEXT("nuxPreload")));
      FNuxConfiguration InlineConfig;
      InlineConfig.PresentationMode = ENuxPresentationMode::InlineOnly;
      Nux->Present(FNuxSource::AppBundle(TEXT("welcome")), InlineConfig, FNuxPresentCompletion::CreateLambda([this](const TNuxieResult<UNuxPresentationHandle*>& Res) {
        Test->TestFalse(TEXT("inline_only presentation rejected"), Res.IsSuccess());
        if (!Res.IsSuccess())
        {
          Test->TestEqual(TEXT("inline_only native code"), Res.GetError().NativeCode, FString(TEXT("unsupportedOperation")));
        }
        bInlineRejected = true;
      }));
      FNuxConfiguration Config;
      Config.Resources.Add(TEXT("userName"), FNuxValue::String(TEXT("Levi")));
      Config.Resources.Add(TEXT("largeMoment"), FNuxValue::MomentMilliseconds(9007199254740993LL));
      Config.ColorScheme = ENuxColorSchemeMode::Dark;
      Config.StoreMode = ENuxStoreMode::Disabled;
      Config.CppSendHandlers.Add(FNuxExternKey(TEXT("track"), TEXT("analytics")), [this](UNuxExternRequest* Req) {
        bExternHandled = true;
        Test->TestEqual(TEXT("extern library forwarded"), Req->Call.Library, FString(TEXT("analytics")));
        Test->TestEqual(TEXT("extern name forwarded"), Req->Call.Name, FString(TEXT("track")));
        const FNuxValue* TsArg = Req->Call.Arguments.Find(TEXT("ts"));
        Test->TestNotNull(TEXT("ts argument present"), TsArg);
        if (TsArg)
        {
          Test->TestTrue(TEXT("incoming 64-bit moment preserved"), TsArg->ToTaggedJson().Contains(TEXT("9007199254740993")));
        }
        const FNuxValue* RecArg = Req->Call.Arguments.Find(TEXT("rec"));
        Test->TestNotNull(TEXT("rec argument present"), RecArg);
        if (RecArg)
        {
          Test->TestTrue(TEXT("incoming case-distinct record preserves ID and id"),
            RecArg->ToTaggedJson().Contains(TEXT("\"ID\":{\"t\":\"string\",\"v\":\"upper\"}"))
            && RecArg->ToTaggedJson().Contains(TEXT("\"id\":{\"t\":\"string\",\"v\":\"lower\"}")));
        }
        Req->CompleteValue(FNuxValue::MomentMilliseconds(9007199254740993LL));
      });

      Nux->Present(FNuxSource::AppBundle(TEXT("welcome")), Config, FNuxPresentCompletion::CreateLambda([this](const TNuxieResult<UNuxPresentationHandle*>& Res) {
        Test->TestTrue(TEXT("zero-cloud present succeeds"), Res.IsSuccess());
        if (Res.IsSuccess()) Handle.Reset(Res.GetValue());
        bPresented = true;
      }));
      Phase = 2;
      return false;
    }

    if (Phase == 2 && bPresented && Handle.IsValid())
    {
      const FNuxieDiagnostics StandaloneDiag = Nux->Diagnose();
      Test->TestEqual(TEXT("standalone diagnose wrapper version"), StandaloneDiag.WrapperVersion, FString(TEXT("0.12.0")));
      Test->TestTrue(TEXT("standalone diagnose bridge compatible"), StandaloneDiag.bNativeAvailable && StandaloneDiag.bBridgeCompatible);
      Test->TestEqual(TEXT("standalone diagnose reports active session"), StandaloneDiag.ActiveStandaloneSessions, 1);

      // Verify outbound startPayloadJson preserved lossless 64-bit integer.
      bool bSawLosslessStart = false;
      for (const auto& Call : Fixture->Calls)
      {
        if (Call.Key == TEXT("nuxPresent"))
        {
          FString StartPayload;
          if (Call.Value && Call.Value->TryGetStringField(TEXT("startPayloadJson"), StartPayload)
            && StartPayload.Contains(TEXT("9007199254740993")))
          {
            bSawLosslessStart = true;
          }
        }
      }
      Test->TestTrue(TEXT("outbound startPayloadJson preserved 64-bit moment"), bSawLosslessStart);

      Handle->SetResource(TEXT("points"), FNuxValue::DurationMilliseconds(900));
      Handle->SetColorScheme(ENuxColorSchemeMode::Light);

      // Emit raw extern call with lossless 64-bit int and case-distinct nested record keys.
      const FString RawExtern = FString::Printf(
        TEXT("{\"standalone\":true,\"name\":\"nuxExternCall\",\"payload\":{\"requestId\":\"ext-1\",\"sessionId\":\"%s\",\"kind\":\"send\",\"library\":\"analytics\",\"name\":\"track\",\"awaited\":false,\"arguments\":{\"ts\":{\"t\":\"moment_ms\",\"v\":9007199254740993},\"rec\":{\"t\":\"record\",\"v\":{\"id\":{\"t\":\"string\",\"v\":\"lower\"},\"ID\":{\"t\":\"string\",\"v\":\"upper\"}}}}}}"),
        *Handle->SessionId);
      Fixture->EmitRaw(RawExtern);

      // Emit awaited extern call with case-colliding top-level arguments; must be rejected with shape failure.
      const int64 FutureMs = FDateTime::UtcNow().ToUnixTimestamp() * 1000LL + 60000LL;
      const FString CollidingExtern = FString::Printf(
        TEXT("{\"standalone\":true,\"name\":\"nuxExternCall\",\"payload\":{\"requestId\":\"ext-collide\",\"sessionId\":\"%s\",\"kind\":\"source\",\"library\":\"analytics\",\"name\":\"track\",\"awaited\":true,\"expiresAtMs\":%s,\"arguments\":{\"id\":{\"t\":\"string\",\"v\":\"a\"},\"ID\":{\"t\":\"string\",\"v\":\"b\"}}}}"),
        *Handle->SessionId,
        *LexToString(FutureMs));
      Fixture->EmitRaw(CollidingExtern);

      auto OutcomePayload = MakeShared<FJsonObject>();
      OutcomePayload->SetStringField(TEXT("sessionId"), Handle->SessionId);
      OutcomePayload->SetStringField(TEXT("kind"), TEXT("dismissed"));
      OutcomePayload->SetStringField(TEXT("reason"), TEXT("done"));
      Fixture->EmitStandalone(TEXT("nuxOutcome"), OutcomePayload);

      Phase = 3;
      return false;
    }

    if (Phase == 3 && bInlineRejected && bExternHandled && Handle.IsValid() && Handle->bHasOutcome)
    {
      Test->TestTrue(TEXT("dismissed outcome settled"), Handle->Outcome.Kind == ENuxOutcomeKind::Dismissed);
      Test->TestEqual(TEXT("dismissed reason preserved"), Handle->Outcome.Reason, FString(TEXT("done")));
      bool bSawLosslessExternReply = false;
      bool bSawCollisionShapeFailure = false;
      for (const auto& Call : Fixture->Calls)
      {
        if (Call.Key == TEXT("completeNuxExternCall") && Call.Value)
        {
          FString ReqId, ResultJson;
          Call.Value->TryGetStringField(TEXT("requestId"), ReqId);
          Call.Value->TryGetStringField(TEXT("resultJson"), ResultJson);
          if (ReqId == TEXT("ext-1") && ResultJson.Contains(TEXT("9007199254740993")))
          {
            bSawLosslessExternReply = true;
          }
          if (ReqId == TEXT("ext-collide") && ResultJson.Contains(TEXT("\"code\":\"shape\"")))
          {
            bSawCollisionShapeFailure = true;
          }
        }
      }
      Test->TestTrue(TEXT("extern completion preserved 64-bit moment"), bSawLosslessExternReply);
      Test->TestTrue(TEXT("case-colliding extern arguments rejected with shape failure"), bSawCollisionShapeFailure);

      // Tear down GameInstance and ensure Preload after Deinitialize fails without reattaching.
      Instance->Shutdown();
      Test->TestFalse(TEXT("router released after shutdown"), FNuxieTransportRouter::HasActiveConsumers());
      Nux->Preload(FNuxSource::AppBundle(TEXT("welcome")), FNuxieCompletion::CreateLambda([this](const FNuxieResult& Res) {
        Test->TestFalse(TEXT("preload after shutdown rejected"), Res.IsSuccess());
        if (!Res.IsSuccess())
        {
          Test->TestEqual(TEXT("preload after shutdown error code"), Res.GetError().Code, ENuxieErrorCode::SDKShutdown);
        }
        bShutdownRejected = true;
      }));
      Test->TestFalse(TEXT("router not reacquired after shutdown"), FNuxieTransportRouter::HasActiveConsumers());

      // Verify incompatible bridge version fails with IncompatibleBridge.
      Fixture->BridgeVersion = 0;
      TStrongObjectPtr<UGameInstance> BadInstance{NewObject<UGameInstance>()};
      BadInstance->Init();
      UNuxSubsystem* BadNux = BadInstance->GetSubsystem<UNuxSubsystem>();
      BadNux->Preload(FNuxSource::AppBundle(TEXT("welcome")), FNuxieCompletion::CreateLambda([this, BadInstance](const FNuxieResult& Res) {
        Test->TestFalse(TEXT("incompatible bridge preload rejected"), Res.IsSuccess());
        if (!Res.IsSuccess())
        {
          Test->TestEqual(TEXT("incompatible bridge error code"), Res.GetError().Code, ENuxieErrorCode::IncompatibleBridge);
        }
        if (BadInstance.IsValid()) BadInstance->Shutdown();
        bBadBridgeRejected = true;
      }));
      Phase = 4;
      return false;
    }

    if (Phase == 4 && bShutdownRejected && bBadBridgeRejected)
    {
      FNuxieTransportRouter::SetTestTransport({});
      return true;
    }

    return false;
  }
};
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxStandaloneValuesTest, "Nuxie.Standalone.ValuesAndValidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxStandaloneValuesTest::RunTest(const FString&)
{
  FNuxValue Num, ListVal, RecVal, Parsed;
  FString Err;
  TestTrue(TEXT("finite number succeeds"), FNuxValue::TryNumber(42.5, Num, Err));
  TestFalse(TEXT("NaN rejected"), FNuxValue::TryNumber(std::numeric_limits<double>::quiet_NaN(), Num, Err));
  TestTrue(TEXT("list succeeds"), FNuxValue::TryList({FNuxValue::Null(), FNuxValue::Bool(true), FNuxValue::DurationMilliseconds(1500), FNuxValue::MomentMilliseconds(1797242087000LL)}, ListVal, Err));
  TMap<FString, FNuxValue> Fields;
  Fields.Add(TEXT("nested"), ListVal);
  Fields.Add(TEXT("title"), FNuxValue::String(TEXT("Standalone")));
  TestTrue(TEXT("record succeeds"), FNuxValue::TryRecord(Fields, RecVal, Err));
  TestTrue(TEXT("round-trip tagged json succeeds"), FNuxValue::TryParseTaggedJson(RecVal.ToTaggedJson(), Parsed, Err));
  TestEqual(TEXT("round-trip preserves tagged json"), Parsed.ToTaggedJson(), RecVal.ToTaggedJson());
  TestTrue(TEXT("duration kind preserved"), FNuxValue::DurationMilliseconds(500).GetKind() == ENuxValueKind::DurationMilliseconds);
  TestTrue(TEXT("moment kind preserved"), FNuxValue::MomentMilliseconds(500).GetKind() == ENuxValueKind::MomentMilliseconds);

  // Strict JSON validation, case-sensitive equality, lossless 64-bit integer round-trips, and case-distinct record keys.
  FNuxValue Invalid;
  TestFalse(TEXT("coerced string rejected"), FNuxValue::TryParseTaggedJson(TEXT("{\"t\":\"string\",\"v\":42}"), Invalid, Err));
  TestFalse(TEXT("fractional duration rejected"), FNuxValue::TryParseTaggedJson(TEXT("{\"t\":\"duration_ms\",\"v\":1.5}"), Invalid, Err));
  TestFalse(TEXT("tiny fractional duration rejected"), FNuxValue::TryParseTaggedJson(TEXT("{\"t\":\"duration_ms\",\"v\":1.0000001}"), Invalid, Err));
  TestFalse(TEXT("uppercase tag rejected"), FNuxValue::TryParseTaggedJson(TEXT("{\"t\":\"NULL\"}"), Invalid, Err));
  TestFalse(TEXT("escaped null character rejected"), FNuxValue::TryParseTaggedJson(TEXT("{\"t\":\"string\",\"v\":\"a\\u0000b\"}"), Invalid, Err));
  TestTrue(TEXT("case-sensitive string inequality"), FNuxValue::String(TEXT("A")) != FNuxValue::String(TEXT("a")));
  FNuxValue ParsedNull;
  TestTrue(TEXT("null parses"), FNuxValue::TryParseTaggedJson(TEXT("{ \"t\" : \"null\" }"), ParsedNull, Err));
  TestTrue(TEXT("null equals parsed null"), FNuxValue::Null() == ParsedNull);

  const FNuxValue Int64Val = FNuxValue::MomentMilliseconds(9007199254740993LL);
  FNuxValue RoundTrippedInt64;
  TestTrue(TEXT("lossless 64-bit int round-trips"), FNuxValue::TryParseTaggedJson(Int64Val.ToTaggedJson(), RoundTrippedInt64, Err));
  TestEqual(TEXT("lossless 64-bit int preserved across round-trip"), RoundTrippedInt64.ToTaggedJson(), FString(TEXT("{\"t\":\"moment_ms\",\"v\":9007199254740993}")));

  FNuxValue MinInt64Val;
  TestTrue(TEXT("MIN_int64 round-trips"), FNuxValue::TryParseTaggedJson(FNuxValue::DurationMilliseconds(MIN_int64).ToTaggedJson(), MinInt64Val, Err));
  TestEqual(TEXT("MIN_int64 preserved"), MinInt64Val.ToTaggedJson(), FString(TEXT("{\"t\":\"duration_ms\",\"v\":-9223372036854775808}")));

  FNuxValue CaseRecord;
  TestTrue(TEXT("case-distinct record parses"), FNuxValue::TryParseTaggedJson(
    TEXT("{\"t\":\"record\",\"v\":{\"id\":{\"t\":\"string\",\"v\":\"lower\"},\"ID\":{\"t\":\"string\",\"v\":\"upper\"}}}"),
    CaseRecord,
    Err));
  TestEqual(TEXT("case-distinct record preserves both keys in canonical order"),
    CaseRecord.ToTaggedJson(),
    FString(TEXT("{\"t\":\"record\",\"v\":{\"ID\":{\"t\":\"string\",\"v\":\"upper\"},\"id\":{\"t\":\"string\",\"v\":\"lower\"}}}")));

  TestTrue(TEXT("case-sensitive extern key inequality"), FNuxExternKey(TEXT("track")) != FNuxExternKey(TEXT("Track")));
  return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxStandaloneWireConformanceTest, "Nuxie.Standalone.WireConformance", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxStandaloneWireConformanceTest::RunTest(const FString&)
{
  const TCHAR* ValidVectors[] = {
    TEXT("{\"t\":\"null\"}"),
    TEXT("{\"t\":\"bool\",\"v\":true}"),
    TEXT("{\"t\":\"bool\",\"v\":false}"),
    TEXT("{\"t\":\"number\",\"v\":0}"),
    TEXT("{\"t\":\"number\",\"v\":42}"),
    TEXT("{\"t\":\"number\",\"v\":-17}"),
    TEXT("{\"t\":\"number\",\"v\":3.14159}"),
    TEXT("{\"t\":\"number\",\"v\":-0.25}"),
    TEXT("{\"t\":\"string\",\"v\":\"\"}"),
    TEXT("{\"t\":\"string\",\"v\":\"Hello Nuxie\"}"),
    TEXT("{\"t\":\"duration_ms\",\"v\":5000}"),
    TEXT("{\"t\":\"duration_ms\",\"v\":-250}"),
    TEXT("{\"t\":\"moment_ms\",\"v\":1735689600000}"),
    TEXT("{\"t\":\"list\",\"v\":[{\"t\":\"number\",\"v\":1},{\"t\":\"string\",\"v\":\"two\"},{\"t\":\"bool\",\"v\":true},{\"t\":\"null\"}]}"),
    TEXT("{\"t\":\"record\",\"v\":{\"enabled\":{\"t\":\"bool\",\"v\":true},\"count\":{\"t\":\"number\",\"v\":3},\"label\":{\"t\":\"string\",\"v\":\"pro\"}}}"),
    TEXT("{\"t\":\"record\",\"v\":{\"user\":{\"t\":\"record\",\"v\":{\"id\":{\"t\":\"string\",\"v\":\"usr_42\"},\"scores\":{\"t\":\"list\",\"v\":[{\"t\":\"number\",\"v\":-10},{\"t\":\"number\",\"v\":99.5}]},\"joinedAt\":{\"t\":\"moment_ms\",\"v\":1735689600000}}},\"retryAfter\":{\"t\":\"duration_ms\",\"v\":1500}}}"),
  };
  for (const TCHAR* Raw : ValidVectors)
  {
    FNuxValue Parsed;
    FString Err;
    TestTrue(FString::Printf(TEXT("conformance valid NuxValue parses: %s"), Raw), FNuxValue::TryParseTaggedJson(Raw, Parsed, Err));
    FNuxValue RoundTripped;
    TestTrue(TEXT("conformance valid NuxValue round-trips"), FNuxValue::TryParseTaggedJson(Parsed.ToTaggedJson(), RoundTripped, Err));
    TestEqual(TEXT("conformance valid NuxValue canonical equality"), RoundTripped.ToTaggedJson(), Parsed.ToTaggedJson());
  }

  const TCHAR* InvalidVectors[] = {
    TEXT("{\"v\":1}"),
    TEXT("{\"t\":\"bytes\",\"v\":\"AAAA\"}"),
    TEXT("{\"t\":\"number\",\"v\":true}"),
    TEXT("{\"t\":\"duration_ms\",\"v\":true}"),
    TEXT("{\"t\":\"moment_ms\",\"v\":false}"),
    TEXT("{\"t\":\"bool\",\"v\":1}"),
    TEXT("{\"t\":\"string\",\"v\":42}"),
    TEXT("{\"t\":\"list\",\"v\":\"not-a-list\"}"),
    TEXT("{\"t\":\"record\",\"v\":[]}"),
  };
  for (const TCHAR* Raw : InvalidVectors)
  {
    FNuxValue Invalid;
    FString Err;
    TestFalse(FString::Printf(TEXT("conformance invalid NuxValue rejected: %s"), Raw), FNuxValue::TryParseTaggedJson(Raw, Invalid, Err));
  }

  // Depth > 64 rejection conformance vector
  FString DeepList = TEXT("{\"t\":\"null\"}");
  for (int32 Depth = 0; Depth < 65; ++Depth)
  {
    DeepList = TEXT("{\"t\":\"list\",\"v\":[") + DeepList + TEXT("]}");
  }
  FNuxValue DeepParsed;
  FString DeepErr;
  TestFalse(TEXT("conformance depth 65 rejected"), FNuxValue::TryParseTaggedJson(DeepList, DeepParsed, DeepErr));

  // Verify signed policy with RFC 8032 test vector 1 key & antiRollbackTrustDomain
  FNuxPublicKey Key;
  Key.Id = TEXT("rfc8032-v1");
  Key.Key = TEXT("nuxpub1:11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo=");
  FNuxTrustPolicy Signed = FNuxTrustPolicy::Signed({Key}, TEXT("com.example.onboarding"));
  Signed.bHasMinimumVersion = true;
  Signed.MinimumVersion = 2;
  Signed.bEnforceMonotonicVersion = true;
  Signed.AntiRollbackTrustDomain = TEXT("com.example.prod.v1");
  FNuxSource Remote = FNuxSource::Remote(TEXT("https://cdn.example.com/bundles/intro.nux"), Signed, ENuxCachePolicy::CacheFirstThenRefresh);
  TestEqual(TEXT("remote source trust domain preserved"), Remote.Trust.AntiRollbackTrustDomain, FString(TEXT("com.example.prod.v1")));
  return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxStandaloneLifecycleTest, "Nuxie.Standalone.ZeroCloudLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxStandaloneLifecycleTest::RunTest(const FString&)
{
  ADD_LATENT_AUTOMATION_COMMAND(FStandaloneLifecycleCommand(this));
  return true;
}
#endif
