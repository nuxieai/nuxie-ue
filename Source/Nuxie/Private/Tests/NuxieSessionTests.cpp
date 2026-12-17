#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "NuxieSession.h"
#include "NuxieObserveFeature.h"
#include "Engine/GameInstance.h"
#include "UObject/StrongObjectPtr.h"

namespace {
using NuxieWire::FObject;
struct FNativeFixture {
  TArray<FString> Messages;
  FString Customer = TEXT("anonymous");
  int32 Generation = 1;
  int32 Configures = 0;
  int32 Shutdowns = 0;
  FString HeldQuery;
  FString HeldSpend;
  FString Session;
  FObject Object() { return MakeShared<FJsonObject>(); }
  FObject Identity() { auto V = Object(); V->SetStringField(TEXT("distinctId"), Customer); V->SetStringField(TEXT("anonymousId"), TEXT("anonymous")); V->SetBoolField(TEXT("isIdentified"), Customer == TEXT("alice")); return V; }
  FObject Snapshot() { auto V = Object(); V->SetStringField(TEXT("identityGeneration"), FString::FromInt(Generation)); V->SetStringField(TEXT("revision"), TEXT("1")); V->SetStringField(TEXT("state"), TEXT("ready")); V->SetObjectField(TEXT("all"), Object()); return V; }
  void Reply(const FString& Id, FObject Value) { auto V = Object(); V->SetStringField(TEXT("requestId"), Id); if (Value) V->SetStringField(TEXT("result"), NuxieWire::Json(Value)); else V->SetField(TEXT("result"), MakeShared<FJsonValueNull>()); Messages.Add(NuxieWire::Json(V)); }
  void Accept(const FString& Json) {
    auto V = NuxieWire::Object(Json); const FString Id = V->GetStringField(TEXT("requestId")); const FString Method = V->GetStringField(TEXT("method")); auto Args = V->GetObjectField(TEXT("arguments"));
    if (Method == TEXT("configure")) {
      ++Configures; Session = NuxieWire::Object(Args->GetStringField(TEXT("configuration")))->GetStringField(TEXT("session"));
      auto R = Object(); R->SetNumberField(TEXT("contract"), 1); R->SetStringField(TEXT("session"), Session); R->SetObjectField(TEXT("identity"), Identity()); R->SetObjectField(TEXT("snapshot"), Snapshot()); Reply(Id, R);
    } else if (Method == TEXT("identify") || Method == TEXT("reset")) {
      ++Generation; Customer = Method == TEXT("identify") ? Args->GetStringField(TEXT("customerId")) : TEXT("rotated");
      auto R = Object(); R->SetObjectField(TEXT("identity"), Identity()); R->SetObjectField(TEXT("snapshot"), Snapshot()); Reply(Id, R);
    } else if (Method == TEXT("hasFeature")) HeldQuery = Id;
    else if (Method == TEXT("spendFeature")) HeldSpend = Id;
    else if (Method == TEXT("refreshFeatures")) Reply(Id, NuxieWire::Object(TEXT("{\"all\":{\"energy\":{\"featureId\":\"energy\",\"allowed\":true,\"isMetered\":true,\"unlimited\":false,\"balance\":2,\"endsAtMs\":null,\"staleAtMs\":null}}}")));
    else if (Method == TEXT("navigate")) Reply(Id, NuxieWire::Object(TEXT("{\"handled\":true}")));
    else if (Method == TEXT("getIdentity")) Reply(Id, Identity());
    else { if (Method == TEXT("shutdown")) ++Shutdowns; Reply(Id, nullptr); }
  }
  void ReleaseQuery() { Reply(HeldQuery, NuxieWire::Object(TEXT("{\"featureId\":\"energy\",\"allowed\":true,\"isMetered\":true,\"unlimited\":false,\"balance\":2,\"endsAtMs\":null,\"staleAtMs\":null}"))); }
  void ReleaseSpend() { Reply(HeldSpend, NuxieWire::Object(TEXT("{\"featureId\":\"energy\",\"operation\":\"saved\",\"amount\":1,\"spent\":true,\"reason\":null,\"balance\":0,\"unlimited\":false}"))); }
};
class FFixtureTransport : public INuxieNativeTransport {
  TSharedRef<FNativeFixture> Fixture;
public:
  explicit FFixtureTransport(TSharedRef<FNativeFixture> InFixture) : Fixture(InFixture) {}
  int32 ContractVersion() override { return 1; }
  bool Submit(const FString& Request) override { Fixture->Accept(Request); return true; }
  bool Poll(FString& Message) override { if (Fixture->Messages.IsEmpty()) return false; Message = Fixture->Messages[0]; Fixture->Messages.RemoveAt(0); return true; }
};
class FLifecycleCommand : public IAutomationLatentCommand {
  FAutomationTestBase* Test;
  TSharedRef<FNativeFixture> Fixture = MakeShared<FNativeFixture>();
  TStrongObjectPtr<UGameInstance> InstanceA{NewObject<UGameInstance>()};
  TStrongObjectPtr<UGameInstance> InstanceB{NewObject<UGameInstance>()};
  TStrongObjectPtr<UNuxieSubsystem> A{NewObject<UNuxieSubsystem>(InstanceA.Get())};
  TStrongObjectPtr<UNuxieSubsystem> B{NewObject<UNuxieSubsystem>(InstanceB.Get())};
  FNuxieOptions Options;
  int32 Phase = 0, SetupReplies = 0, BurstReplies = 0, BurstRejected = 0;
  bool bIdentityOverloaded = false, bAfterTeardown = false, bNextOwner = false;
  bool bOtherRejected = false, bIdentified = false, bQueryFinished = false, bReset = false, bConsumed = false, bTimedOut = false, bShutdown = false, bReconfigured = false;
  double Started = FPlatformTime::Seconds();
public:
  explicit FLifecycleCommand(FAutomationTestBase* InTest) : Test(InTest) { Options.AndroidPublicKey = TEXT("public_test"); Options.IOSPublicKey = TEXT("public_test"); }
  bool Update() override {
    if (Phase == 8) { if (bShutdown) { FNuxieSession::SetTestTransport({}); return true; } return false; }
    if (FPlatformTime::Seconds() - Started > 60) { Test->AddError(TEXT("Lifecycle test timed out.")); A->Shutdown(FNuxieCompletion::CreateLambda([this](const FNuxieResult&) { bShutdown = true; })); Phase = 8; return false; }
    if (Phase == 0) {
      FNuxieSession::SetTestTransport([State = Fixture]() { return MakeUnique<FFixtureTransport>(State); });
      auto Done = FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) { Test->TestTrue(TEXT("configure succeeds"), R.IsSuccess()); ++SetupReplies; });
      A->Configure(Options, Done); A->Configure(Options, Done);
      B->Configure(Options, FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) { Test->TestTrue(TEXT("other game instance cannot share native identity"), R.GetError().Code == ENuxieErrorCode::SessionInUse); bOtherRejected = true; }));
      Phase = 1;
    } else if (Phase == 1 && SetupReplies == 2 && bOtherRejected) {
      Test->TestEqual(TEXT("equivalent setup calls share native setup"), Fixture->Configures, 1);
      A->CheckFeature(TEXT("energy"), FNuxieFeatureQuery(), FNuxieFeatureCompletion::CreateLambda([this](const TNuxieResult<FNuxieFeatureAccess>& R) { Test->TestTrue(TEXT("old query is fenced"), !R.IsSuccess() && R.GetError().Code == ENuxieErrorCode::IdentityChanged); bQueryFinished = true; }));
      A->Identify(TEXT("alice"), FNuxieIdentityOptions(), FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) { Test->TestTrue(TEXT("identify succeeds"), R.IsSuccess()); bIdentified = true; })); Phase = 2;
    } else if (Phase == 2 && bIdentified) { Fixture->ReleaseQuery(); Phase = 3; }
    else if (Phase == 3 && bQueryFinished) {
      Test->TestEqual(TEXT("snapshot customer adopted atomically"), A->GetFeatureSnapshot().CustomerId, FString(TEXT("alice")));
      FNuxieSpendCommand Command; Command.Operation = TEXT("saved"); Command.Amount = 1;
      A->SpendFeature(TEXT("energy"), Command, FNuxieSpendCompletion::CreateLambda([this](const TNuxieResult<FNuxieSpendResult>& R) { Test->TestTrue(TEXT("admitted original-customer spend result survives reset"), R.IsSuccess()); if (R.IsSuccess()) { Test->TestEqual(TEXT("spend operation preserved"), R.GetValue().Operation, FString(TEXT("saved"))); Test->TestTrue(TEXT("last unit spent"), R.GetValue().bSpent); Test->TestEqual(TEXT("remaining balance zero"), R.GetValue().Balance, int64(0)); } bConsumed = true; }));
      A->Reset(FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) { Test->TestTrue(TEXT("reset succeeds"), R.IsSuccess()); bReset = true; })); Phase = 4;
    } else if (Phase == 4 && bReset) { Fixture->ReleaseSpend(); Phase = 5; }
    else if (Phase == 5 && bConsumed) {
      Test->TestEqual(TEXT("receipt does not replace new customer state"), A->GetFeatureSnapshot().CustomerId, FString(TEXT("rotated")));
      A->CheckFeature(TEXT("energy"), FNuxieFeatureQuery(), FNuxieFeatureCompletion::CreateLambda([this](const TNuxieResult<FNuxieFeatureAccess>& R) { Test->TestTrue(TEXT("missing native reply times out"), !R.IsSuccess() && R.GetError().Code == ENuxieErrorCode::OperationTimeout); bTimedOut = true; }));
      FNuxieSession::AdvanceTestClock(91); Phase = 6;
    } else if (Phase == 6 && bTimedOut) { A->Shutdown(FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) { Test->TestTrue(TEXT("shutdown acknowledged"), R.IsSuccess()); bShutdown = true; })); Phase = 7; }
    else if (Phase == 7 && bShutdown) {
      Test->TestTrue(TEXT("shutdown clears state"), A->GetStatus().Kind == ENuxieStatusKind::Unconfigured);
      bShutdown = false;
      A->Configure(Options, FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) {
        Test->TestTrue(TEXT("shutdown cancels in-flight configuration"), R.GetError().Code == ENuxieErrorCode::SDKShutdown);
        Test->TestTrue(TEXT("cancelled setup cannot overwrite ShuttingDown with Failed"), A->GetStatus().Kind == ENuxieStatusKind::ShuttingDown);
        A->Shutdown(FNuxieCompletion());
      }));
      A->Shutdown(FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) { Test->TestTrue(TEXT("reentrant shutdown succeeds"), R.IsSuccess()); bShutdown = true; }));
      Phase = 9;
    } else if (Phase == 9 && bShutdown) {
      Test->TestEqual(TEXT("reentrant cancellation sends one native shutdown per session"), Fixture->Shutdowns, 2);
      bShutdown = false;
      A->Configure(Options, FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) {
        Test->TestTrue(TEXT("setup before callback reconfiguration succeeds"), R.IsSuccess());
        A->Shutdown(FNuxieCompletion::CreateLambda([this](const FNuxieResult& Closed) {
          Test->TestTrue(TEXT("shutdown callback may reconfigure"), Closed.IsSuccess());
          A->Configure(Options, FNuxieCompletion::CreateLambda([this](const FNuxieResult& Reopened) {
            Test->TestTrue(TEXT("old poller cannot steal new session reply"), Reopened.IsSuccess()); bReconfigured = true;
          }));
        }));
      }));
      Phase = 10;
    } else if (Phase == 10 && bReconfigured) {
      for (int32 Index = 0; Index < 65; ++Index) {
        A->GetIdentity(FNuxieIdentityCompletion::CreateLambda([this](const TNuxieResult<FNuxieIdentity>& R) {
          if (R.IsSuccess()) ++BurstReplies;
          else { Test->TestTrue(TEXT("excess admission fails explicitly"), R.GetError().Code == ENuxieErrorCode::Overloaded); ++BurstRejected; }
        }));
      }
      A->Identify(TEXT("unadmitted"), FNuxieIdentityOptions(), FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) {
        Test->TestTrue(TEXT("identity saturation rejects without changing customer"), R.GetError().Code == ENuxieErrorCode::Overloaded);
        Test->TestTrue(TEXT("rejected identity preserves ready session"), A->GetStatus().Kind == ENuxieStatusKind::Ready);
        Test->TestEqual(TEXT("rejected identity preserves snapshot customer"), A->GetFeatureSnapshot().CustomerId, FString(TEXT("rotated")));
        bIdentityOverloaded = true;
      }));
      Phase = 11;
    } else if (Phase == 11 && BurstReplies + BurstRejected == 65 && bIdentityOverloaded) {
      Test->TestEqual(TEXT("reserved admission settles every accepted operation"), BurstReplies, 64);
      Test->TestEqual(TEXT("excess operation rejected"), BurstRejected, 1);
      A->CheckFeature(TEXT("energy"), FNuxieFeatureQuery(), FNuxieFeatureCompletion::CreateLambda([this](const TNuxieResult<FNuxieFeatureAccess>&) { bAfterTeardown = true; }));
      A->Configure(Options, FNuxieCompletion::CreateLambda([this](const FNuxieResult&) { bAfterTeardown = true; }));
      A->CheckFeature(TEXT(""), FNuxieFeatureQuery(), FNuxieFeatureCompletion::CreateLambda([this](const TNuxieResult<FNuxieFeatureAccess>&) { bAfterTeardown = true; }));
      A->Deinitialize();
      Fixture->ReleaseQuery();
      Test->TestFalse(TEXT("deinitialization fences pending gameplay callbacks immediately"), bAfterTeardown);
      Phase = 12;
    } else if (Phase == 12 && !FNuxieSession::HasNativeOwner()) {
      Test->TestFalse(TEXT("late native query cannot reach a deinitialized but still alive UObject"), bAfterTeardown);
      B->Configure(Options, FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) { Test->TestTrue(TEXT("teardown drains native ownership for the next game instance"), R.IsSuccess()); bNextOwner = true; }));
      Phase = 13;
    } else if (Phase == 13 && bNextOwner) {
      B->Shutdown(FNuxieCompletion::CreateLambda([this](const FNuxieResult&) { bShutdown = true; })); Phase = 8;
    }
    return false;
  }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxieSessionLifecycle, "Nuxie.Contract.SessionLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxieSessionLifecycle::RunTest(const FString&) { ADD_LATENT_AUTOMATION_COMMAND(FLifecycleCommand(this)); return true; }
namespace {
class FDeferredBudgetCommand : public IAutomationLatentCommand {
  FAutomationTestBase* Test;
  TSharedPtr<TMap<uint64, int32>> PerFrame = MakeShared<TMap<uint64, int32>>();
  TSharedPtr<int32> Delivered = MakeShared<int32>(0);
  bool Started = false;
  double Deadline = 0;
public:
  explicit FDeferredBudgetCommand(FAutomationTestBase* InTest) : Test(InTest) {}
  bool Update() override {
    if (!Started) {
      Started = true; Deadline = FPlatformTime::Seconds() + 10;
      for (int32 Index = 0; Index < 600; ++Index) {
        FNuxieSession::Defer([Frames = PerFrame, Count = Delivered]() {
          ++Frames->FindOrAdd(GFrameCounter); ++*Count;
          // Exercise work scheduled during delivery, as an App Action handler does.
          FNuxieSession::Defer([Frames, Count]() { ++Frames->FindOrAdd(GFrameCounter); ++*Count; });
        });
      }
      Test->TestEqual(TEXT("completion remains deferred"), *Delivered, 0);
      return false;
    }
    if (*Delivered < 1200 && FPlatformTime::Seconds() < Deadline) return false;
    Test->TestEqual(TEXT("all initial and nested callbacks settle"), *Delivered, 1200);
    for (const auto& Entry : *PerFrame) Test->TestTrue(TEXT("deferred work yields after 256 callbacks in one frame"), Entry.Value <= 256);
    Test->TestTrue(TEXT("burst spans multiple engine frames"), PerFrame->Num() >= 5);
    return true;
  }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxieDeferredBudget, "Nuxie.Contract.DeferredBudget", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxieDeferredBudget::RunTest(const FString&) { ADD_LATENT_AUTOMATION_COMMAND(FDeferredBudgetCommand(this)); return true; }
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxieFeatureObserver, "Nuxie.Contract.FeatureObserver", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxieFeatureObserver::RunTest(const FString&) {
  TStrongObjectPtr<UGameInstance> Instance(NewObject<UGameInstance>());
  Instance->Init();
  auto* Client = Instance->GetSubsystem<UNuxieSubsystem>();
  TStrongObjectPtr<UNuxieObserveFeature> Energy(UNuxieObserveFeature::ObserveFeature(Instance.Get(), TEXT("energy")));
  TStrongObjectPtr<UNuxieObserveFeature> Coins(UNuxieObserveFeature::ObserveFeature(Instance.Get(), TEXT("coins")));
  Energy->Activate(); Coins->Activate();
  TestTrue(TEXT("new observer reports unknown access"), Energy->State.Kind == ENuxieFeatureStateKind::Unknown && !Energy->State.bHasAccess);
  FNuxieFeatureSnapshot Snapshot;
  Snapshot.Kind = ENuxieFeatureStateKind::Ready;
  Snapshot.CustomerId = TEXT("alice"); Snapshot.IdentityGeneration = TEXT("2"); Snapshot.Revision = TEXT("9007199254740993");
  FNuxieFeatureAccess Access; Access.bHasBalance = true; Access.Balance = 0; Access.bAllowed = false;
  Snapshot.All.Add(TEXT("energy"), Access);
  Client->OnFeaturesChanged.Broadcast(Snapshot);
  TestTrue(TEXT("zero balance remains present in selected feature"), Energy->State.bHasAccess && Energy->State.Access.bHasBalance && Energy->State.Access.Balance == 0);
  TestFalse(TEXT("another feature remains missing, not denied"), Coins->State.bHasAccess);
  TestEqual(TEXT("observer retains exact revision"), Energy->State.Revision, Snapshot.Revision);
  TestEqual(TEXT("observer retains customer"), Energy->State.CustomerId, Snapshot.CustomerId);
  Energy->Cancel();
  Client->OnFeaturesChanged.Broadcast(FNuxieFeatureSnapshot());
  TestTrue(TEXT("cancelled observer no longer receives updates"), Energy->State.Kind == ENuxieFeatureStateKind::Ready);
  TestTrue(TEXT("active observer receives identity invalidation"), Coins->State.Kind == ENuxieFeatureStateKind::Unknown && Coins->State.CustomerId.IsEmpty());
  Instance->Shutdown();
  Client->OnFeaturesChanged.Broadcast(Snapshot);
  TestTrue(TEXT("game-instance teardown cancels remaining observers while objects remain alive"), Coins->State.Kind == ENuxieFeatureStateKind::Unknown);
  return true;
}

namespace {
struct FWebFunnelNativeFixture {
  TArray<FString> Messages;
  TArray<FString> Methods;
  FString ConfiguredWebCheckoutRouting;
  FString Session;
  static NuxieWire::FObject Obj() { return MakeShared<FJsonObject>(); }
  static NuxieWire::FObject Identity() {
    auto V = Obj();
    V->SetStringField(TEXT("distinctId"), TEXT("alice"));
    V->SetStringField(TEXT("anonymousId"), TEXT("anon"));
    V->SetBoolField(TEXT("isIdentified"), true);
    return V;
  }
  static NuxieWire::FObject Snapshot() {
    auto V = Obj();
    V->SetStringField(TEXT("identityGeneration"), TEXT("1"));
    V->SetStringField(TEXT("revision"), TEXT("1"));
    V->SetStringField(TEXT("state"), TEXT("ready"));
    V->SetObjectField(TEXT("all"), Obj());
    return V;
  }
  static NuxieWire::FObject SampleClaim() {
    return NuxieWire::Object(TEXT("{\"status\":\"redeemed\",\"outcome\":\"merged\",\"kind\":\"breakout_return\",\"personId\":\"per_1\",\"entitlements\":{\"pro\":true},\"features\":{},\"breakoutId\":\"brk_77\"}"));
  }
  static NuxieWire::FObject SampleSession() {
    return NuxieWire::Object(TEXT("{\"breakoutId\":\"brk_77\",\"entryUrl\":\"https://calm.nuxie.app/b/entry77\",\"expiresAtMs\":1900000000000}"));
  }
  void Reply(const FString& Id, NuxieWire::FObject Value) {
    auto V = Obj();
    V->SetStringField(TEXT("requestId"), Id);
    if (Value) V->SetStringField(TEXT("result"), NuxieWire::Json(Value));
    else V->SetField(TEXT("result"), MakeShared<FJsonValueNull>());
    Messages.Add(NuxieWire::Json(V));
  }
  void EmitWebClaimEvent() {
    auto E = Obj();
    E->SetStringField(TEXT("session"), Session);
    E->SetStringField(TEXT("identityGeneration"), TEXT("1"));
    E->SetStringField(TEXT("name"), TEXT("webClaimRedeemed"));
    E->SetObjectField(TEXT("payload"), SampleClaim());
    Messages.Add(NuxieWire::Json(E));
  }
  void Accept(const FString& Json) {
    auto V = NuxieWire::Object(Json);
    const FString Id = V->GetStringField(TEXT("requestId"));
    const FString Method = V->GetStringField(TEXT("method"));
    auto Args = V->GetObjectField(TEXT("arguments"));
    Methods.Add(Method);
    if (Method == TEXT("configure")) {
      auto Cfg = NuxieWire::Object(Args->GetStringField(TEXT("configuration")));
      Session = Cfg->GetStringField(TEXT("session"));
      Cfg->TryGetStringField(TEXT("webCheckoutRouting"), ConfiguredWebCheckoutRouting);
      auto R = Obj();
      R->SetNumberField(TEXT("contract"), 1);
      R->SetStringField(TEXT("session"), Session);
      R->SetObjectField(TEXT("identity"), Identity());
      R->SetObjectField(TEXT("snapshot"), Snapshot());
      Reply(Id, R);
    } else if (Method == TEXT("canHandleWebClaimUrl")) {
      const FString Url = Args->GetStringField(TEXT("url"));
      auto R = Obj();
      R->SetBoolField(TEXT("canHandle"), Url.Contains(TEXT("/r/")));
      Reply(Id, R);
    } else if (Method == TEXT("handleDeepLink") || Method == TEXT("handleIntent")) {
      auto R = Obj();
      R->SetObjectField(TEXT("result"), SampleClaim());
      Reply(Id, R);
    } else if (Method == TEXT("redeemWebClaim")) {
      Reply(Id, SampleClaim());
    } else if (Method == TEXT("prepareWebBreakout") || Method == TEXT("startWebBreakout")) {
      Reply(Id, SampleSession());
    } else if (Method == TEXT("openWebBreakout") || Method == TEXT("shutdown")) {
      Reply(Id, nullptr);
    } else {
      Reply(Id, nullptr);
    }
  }
};
class FWebFunnelFixtureTransport : public INuxieNativeTransport {
  TSharedRef<FWebFunnelNativeFixture> Fixture;
public:
  explicit FWebFunnelFixtureTransport(TSharedRef<FWebFunnelNativeFixture> InFixture) : Fixture(InFixture) {}
  int32 ContractVersion() override { return 1; }
  bool Submit(const FString& Request) override { Fixture->Accept(Request); return true; }
  bool Poll(FString& Message) override {
    if (Fixture->Messages.IsEmpty()) return false;
    Message = Fixture->Messages[0];
    Fixture->Messages.RemoveAt(0);
    return true;
  }
};
class FWebFunnelFlowCommand : public IAutomationLatentCommand {
  FAutomationTestBase* Test;
  TSharedRef<FWebFunnelNativeFixture> Fixture = MakeShared<FWebFunnelNativeFixture>();
  TStrongObjectPtr<UGameInstance> Instance{NewObject<UGameInstance>()};
  TStrongObjectPtr<UNuxieSubsystem> Client{NewObject<UNuxieSubsystem>(Instance.Get())};
  int32 Phase = 0;
  bool bPreConfigChecked = false, bConfigured = false, bDeepLinkDone = false, bIntentDone = false;
  bool bRedeemed = false, bPrepared = false, bOpened = false, bStarted = false, bShutdown = false;
  FNuxieWebBreakoutSession PreparedSession;
  double StartedAt = FPlatformTime::Seconds();
public:
  explicit FWebFunnelFlowCommand(FAutomationTestBase* InTest) : Test(InTest) {}
  bool Update() override {
    if (Phase == 9) { if (bShutdown) { FNuxieSession::SetTestTransport({}); return true; } return false; }
    if (FPlatformTime::Seconds() - StartedAt > 30) {
      Test->AddError(TEXT("Web funnel session test timed out."));
      Client->Shutdown(FNuxieCompletion::CreateLambda([this](const FNuxieResult&) { bShutdown = true; }));
      Phase = 9;
      return false;
    }
    if (Phase == 0) {
      FNuxieSession::SetTestTransport([State = Fixture]() { return MakeUnique<FWebFunnelFixtureTransport>(State); });
      Client->CanHandleWebClaimUrl(TEXT("https://calm.nuxie.app/r/abc123"), TEXT(""), FNuxieWebClaimCheckCompletion::CreateLambda([this](const TNuxieResult<bool>& R) {
        Test->TestTrue(TEXT("canHandleWebClaimUrl works before configure"), R.IsSuccess() && R.GetValue());
        bPreConfigChecked = true;
      }));
      Phase = 1;
    } else if (Phase == 1 && bPreConfigChecked) {
      FNuxieOptions Opts;
      Opts.AndroidPublicKey = TEXT("pk_test");
      Opts.IOSPublicKey = TEXT("pk_test");
      Opts.WebCheckoutRouting = ENuxieWebCheckoutRouting::PreferWebBreakout;
      Client->Configure(Opts, FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) {
        Test->TestTrue(TEXT("configure with prefer_web_breakout succeeds"), R.IsSuccess());
        bConfigured = true;
      }));
      Phase = 2;
    } else if (Phase == 2 && bConfigured) {
      Test->TestEqual(TEXT("webCheckoutRouting serialized"), Fixture->ConfiguredWebCheckoutRouting, FString(TEXT("prefer_web_breakout")));
      Client->HandleDeepLink(TEXT("https://calm.nuxie.app/r/abc123"), TEXT(""), FNuxieOptionalWebClaimCompletion::CreateLambda([this](const TNuxieResult<FNuxieOptionalWebClaimRedemption>& R) {
        Test->TestTrue(TEXT("handleDeepLink decodes claim"), R.IsSuccess() && R.GetValue().bHasClaim && R.GetValue().Claim.bIsBreakoutReturn);
        bDeepLinkDone = true;
      }));
      Client->HandleIntent(TEXT(""), FNuxieOptionalWebClaimCompletion::CreateLambda([this](const TNuxieResult<FNuxieOptionalWebClaimRedemption>& R) {
        Test->TestTrue(TEXT("handleIntent decodes claim"), R.IsSuccess() && R.GetValue().bHasClaim && R.GetValue().Claim.BreakoutId == TEXT("brk_77"));
        bIntentDone = true;
      }));
      Client->RedeemWebClaim(TEXT("tok_direct"), FNuxieWebClaimCompletion::CreateLambda([this](const TNuxieResult<FNuxieWebClaimRedemptionResult>& R) {
        Test->TestTrue(TEXT("redeemWebClaim succeeds"), R.IsSuccess() && R.GetValue().Outcome == TEXT("merged"));
        bRedeemed = true;
      }));
      Phase = 3;
    } else if (Phase == 3 && bDeepLinkDone && bIntentDone && bRedeemed) {
      FNuxieWebBreakoutRequest Req;
      Req.ExperienceId = TEXT("exp_paywall");
      Req.ProductId = TEXT("price_yearly");
      Client->PrepareWebBreakout(Req, FNuxieWebBreakoutCompletion::CreateLambda([this](const TNuxieResult<FNuxieWebBreakoutSession>& R) {
        Test->TestTrue(TEXT("prepareWebBreakout succeeds"), R.IsSuccess() && R.GetValue().BreakoutId == TEXT("brk_77"));
        if (R.IsSuccess()) PreparedSession = R.GetValue();
        bPrepared = true;
      }));
      Phase = 4;
    } else if (Phase == 4 && bPrepared) {
      Client->OpenWebBreakout(PreparedSession, FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) {
        Test->TestTrue(TEXT("openWebBreakout succeeds"), R.IsSuccess());
        bOpened = true;
      }));
      FNuxieWebBreakoutRequest Req;
      Req.ExperienceId = TEXT("exp_paywall");
      Req.ProductId = TEXT("price_yearly");
      Client->StartWebBreakout(Req, FNuxieWebBreakoutCompletion::CreateLambda([this](const TNuxieResult<FNuxieWebBreakoutSession>& R) {
        Test->TestTrue(TEXT("startWebBreakout succeeds"), R.IsSuccess() && R.GetValue().EntryUrl == TEXT("https://calm.nuxie.app/b/entry77"));
        bStarted = true;
      }));
      Phase = 5;
    } else if (Phase == 5 && bOpened && bStarted) {
      Client->Shutdown(FNuxieCompletion::CreateLambda([this](const FNuxieResult& R) {
        Test->TestTrue(TEXT("shutdown succeeds"), R.IsSuccess());
        bShutdown = true;
      }));
      Phase = 9;
    }
    return false;
  }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNuxieWebFunnelSessionTest, "Nuxie.WebFunnel.SessionLifecycle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNuxieWebFunnelSessionTest::RunTest(const FString&) { ADD_LATENT_AUTOMATION_COMMAND(FWebFunnelFlowCommand(this)); return true; }
#endif
