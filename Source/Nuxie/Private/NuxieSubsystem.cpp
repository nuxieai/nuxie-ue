#include "NuxieSubsystem.h"
#include "NuxieSession.h"
#include "NuxiePurchaseController.h"
#include "NuxieTransportRouter.h"
#include "NuxSubsystem.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformProperties.h"
namespace {
auto Args() { return MakeShared<FJsonObject>(); }
FNuxieError Invalid(const FString& Message) { return NuxieWire::Error(ENuxieErrorCode::InvalidArgument, Message); }
FNuxieError NotConfigured() { return NuxieWire::Error(ENuxieErrorCode::NotConfigured, TEXT("Configure Nuxie first.")); }
void Fail(FNuxieCompletion Completion, FNuxieError Error) { FNuxieSession::Defer([Completion, Error]() { FNuxieResult Result; Result.Error = Error; Completion.ExecuteIfBound(Result); }); }
FNuxieSession::FReply VoidReply(FNuxieCompletion Completion) { return [Completion](NuxieWire::FObject, FNuxieError Error) { FNuxieResult Result; Result.Error = Error; Completion.ExecuteIfBound(Result); }; }
bool Nonempty(const FString& Value) { return !Value.TrimStartAndEnd().IsEmpty(); }
}
void UNuxieSubsystem::Initialize(FSubsystemCollectionBase& Collection) { Super::Initialize(Collection); CompletionLifetime = MakeShared<bool>(true); }
void UNuxieSubsystem::Deinitialize() {
  *CompletionLifetime = false;
  OnDeinitializing.Broadcast();
  OnDeinitializing.Clear();
  InvalidateCheckout();
  if (Session) Session->DetachOwner();
  PurchaseController = nullptr;
  Session.Reset();
  Super::Deinitialize();
}
void UNuxieSubsystem::Configure(const FNuxieOptions& Options, FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); FNuxieSession::Configure(this, Options, MoveTemp(Completion)); }
void UNuxieSubsystem::Shutdown(FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); FNuxieSession::ShutdownFor(this, MoveTemp(Completion)); }
void UNuxieSubsystem::Identify(const FString& CustomerId, const FNuxieIdentityOptions& Options, FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Nonempty(CustomerId)) { Fail(Completion, Invalid(TEXT("Customer ID must not be empty."))); return; }
  if (!Session) { Fail(Completion, NotConfigured()); return; }
  auto Properties = Args(); Properties->SetObjectField(TEXT("properties"), NuxieWire::Object(Options.Properties.ToJson())); Properties->SetObjectField(TEXT("propertiesSetOnce"), NuxieWire::Object(Options.PropertiesSetOnce.ToJson()));
  auto Arguments = Args(); Arguments->SetStringField(TEXT("customerId"), CustomerId); Arguments->SetStringField(TEXT("properties"), NuxieWire::Json(Properties));
  Session->ChangeIdentity(TEXT("identify"), Arguments, MoveTemp(Completion));
}
void UNuxieSubsystem::Reset(FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); if (Session) Session->ChangeIdentity(TEXT("reset"), Args(), MoveTemp(Completion)); else Fail(Completion, NotConfigured()); }
void UNuxieSubsystem::GetIdentity(FNuxieIdentityCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Session) { FNuxieSession::Defer([Completion]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieIdentity>::Failure(NotConfigured())); }); return; }
  Session->Call(TEXT("getIdentity"), Args(), false, [Completion](NuxieWire::FObject Value, FNuxieError Error) {
    FNuxieIdentity Identity;
    if (Error.Code == ENuxieErrorCode::None && !NuxieWire::Identity(Value, Identity)) Error = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid identity response."));
    Completion.ExecuteIfBound(Error.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieIdentity>::Success(Identity) : TNuxieResult<FNuxieIdentity>::Failure(Error));
  });
}
void UNuxieSubsystem::CheckFeature(const FString& FeatureId, const FNuxieFeatureQuery& Query, FNuxieFeatureCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(FeatureId) || Query.RequiredBalance < 1 || Query.RequiredBalance > MAX_int32) Error = Invalid(TEXT("A feature ID and positive 32-bit integer required balance are required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieFeatureAccess>::Failure(Error)); }); return; }
  auto Options = Args(); Options->SetNumberField(TEXT("requiredBalance"), static_cast<double>(Query.RequiredBalance)); Options->SetBoolField(TEXT("refresh"), Query.bRefresh);
  auto Arguments = Args(); Arguments->SetStringField(TEXT("featureId"), FeatureId); Arguments->SetStringField(TEXT("options"), NuxieWire::Json(Options));
  Session->Call(TEXT("hasFeature"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieFeatureAccess Access;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::Access(Value, Access)) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid feature response."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieFeatureAccess>::Success(Access) : TNuxieResult<FNuxieFeatureAccess>::Failure(Failure));
  });
}
void UNuxieSubsystem::SpendFeature(const FString& FeatureId, const FNuxieSpendCommand& Command, FNuxieSpendCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(FeatureId) || !Nonempty(Command.Operation) || Command.Amount < 1 || Command.Amount > MAX_int32) Error = Invalid(TEXT("Feature ID, saved operation ID, and positive 32-bit integer amount are required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieSpendResult>::Failure(Error)); }); return; }
  auto Options = Args(); Options->SetStringField(TEXT("operation"), Command.Operation); Options->SetNumberField(TEXT("amount"), static_cast<double>(Command.Amount));
  auto Arguments = Args(); Arguments->SetStringField(TEXT("featureId"), FeatureId); Arguments->SetStringField(TEXT("options"), NuxieWire::Json(Options));
  Session->Call(TEXT("spendFeature"), Arguments, true, [Completion, Command, FeatureId](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieSpendResult Result;
    if (Failure.Code == ENuxieErrorCode::None && (!NuxieWire::SpendResult(Value, Result) || Result.FeatureId != FeatureId || Result.Operation != Command.Operation || Result.Amount != Command.Amount)) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Spend result does not match the admitted operation."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieSpendResult>::Success(Result) : TNuxieResult<FNuxieSpendResult>::Failure(Failure));
  });
}
void UNuxieSubsystem::RefreshFeatures(FNuxieRefreshFeaturesCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Session) { FNuxieSession::Defer([Completion]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieFeatureCollection>::Failure(NotConfigured())); }); return; }
  Session->Call(TEXT("refreshFeatures"), Args(), false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieFeatureCollection Features;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::FeatureCollection(Value, Features)) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid features response."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieFeatureCollection>::Success(Features) : TNuxieResult<FNuxieFeatureCollection>::Failure(Failure));
  });
}
void UNuxieSubsystem::Trigger(const FString& EventName, const FNuxieProperties& Properties, FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Nonempty(EventName) || EventName.StartsWith(TEXT("$"))) { Fail(Completion, Invalid(TEXT("Use a nonempty customer event name without the reserved $ prefix."))); return; }
  if (!Session) { Fail(Completion, NotConfigured()); return; }
  auto Arguments = Args(); Arguments->SetStringField(TEXT("event"), EventName); Arguments->SetStringField(TEXT("properties"), Properties.ToJson());
  Session->Call(TEXT("trigger"), Arguments, false, VoidReply(MoveTemp(Completion)));
}
void UNuxieSubsystem::Dismiss(FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); if (Session) Session->Call(TEXT("dismiss"), Args(), false, VoidReply(MoveTemp(Completion))); else Fail(Completion, NotConfigured()); }
void UNuxieSubsystem::Navigate(const FString& Url, FNuxieNavigateCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(Url)) Error = Invalid(TEXT("A nonempty navigation URL is required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<bool>::Failure(Error)); }); return; }
  auto Arguments = Args(); Arguments->SetStringField(TEXT("url"), Url);
  Session->Call(TEXT("navigate"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    bool bHandled = false;
    if (Failure.Code == ENuxieErrorCode::None && (!Value || !Value->TryGetBoolField(TEXT("handled"), bHandled))) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid navigate response."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<bool>::Success(bHandled) : TNuxieResult<bool>::Failure(Failure));
  });
}
void UNuxieSubsystem::CanHandleWebClaimUrl(const FString& Url, const FString& ClaimQueryParameter, FNuxieWebClaimCheckCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieSession::CanHandleWebClaimUrl(Url, ClaimQueryParameter, MoveTemp(Completion));
}
void UNuxieSubsystem::HandleDeepLink(const FString& Url, const FString& ClaimQueryParameter, FNuxieOptionalWebClaimCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(Url)) Error = Invalid(TEXT("A nonempty deep link URL is required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieOptionalWebClaimRedemption>::Failure(Error)); }); return; }
  auto Opts = Args();
  if (Nonempty(ClaimQueryParameter)) Opts->SetStringField(TEXT("claimQueryParameter"), ClaimQueryParameter.TrimStartAndEnd());
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("url"), Url);
  Arguments->SetStringField(TEXT("options"), NuxieWire::Json(Opts));
  Session->Call(TEXT("handleDeepLink"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieOptionalWebClaimRedemption Out;
    if (Failure.Code == ENuxieErrorCode::None) {
      const auto* Inner = Value ? Value->Values.Find(TEXT("result")) : nullptr;
      if (!Inner) {
        Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid handleDeepLink response."));
      } else if ((*Inner)->Type != EJson::Null) {
        const NuxieWire::FObject* Obj = nullptr;
        if (!(*Inner)->TryGetObject(Obj) || !Obj || !NuxieWire::WebClaimRedemption(*Obj, Out.Claim)) {
          Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid web claim redemption payload."));
        } else {
          Out.bHasClaim = true;
        }
      }
    }
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieOptionalWebClaimRedemption>::Success(Out) : TNuxieResult<FNuxieOptionalWebClaimRedemption>::Failure(Failure));
  });
}
void UNuxieSubsystem::HandleIntent(const FString& ClaimQueryParameter, FNuxieOptionalWebClaimCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Session) { FNuxieSession::Defer([Completion]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieOptionalWebClaimRedemption>::Failure(NotConfigured())); }); return; }
  auto Opts = Args();
  if (Nonempty(ClaimQueryParameter)) Opts->SetStringField(TEXT("claimQueryParameter"), ClaimQueryParameter.TrimStartAndEnd());
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("options"), NuxieWire::Json(Opts));
  Session->Call(TEXT("handleIntent"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieOptionalWebClaimRedemption Out;
    if (Failure.Code == ENuxieErrorCode::None) {
      const auto* Inner = Value ? Value->Values.Find(TEXT("result")) : nullptr;
      if (!Inner) {
        Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid handleIntent response."));
      } else if ((*Inner)->Type != EJson::Null) {
        const NuxieWire::FObject* Obj = nullptr;
        if (!(*Inner)->TryGetObject(Obj) || !Obj || !NuxieWire::WebClaimRedemption(*Obj, Out.Claim)) {
          Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid web claim redemption payload."));
        } else {
          Out.bHasClaim = true;
        }
      }
    }
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieOptionalWebClaimRedemption>::Success(Out) : TNuxieResult<FNuxieOptionalWebClaimRedemption>::Failure(Failure));
  });
}
void UNuxieSubsystem::RedeemWebClaimUrl(const FString& Url, const FString& ClaimQueryParameter, FNuxieWebClaimCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(Url)) Error = Invalid(TEXT("A nonempty web claim URL is required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieWebClaimRedemptionResult>::Failure(Error)); }); return; }
  auto Opts = Args();
  if (Nonempty(ClaimQueryParameter)) Opts->SetStringField(TEXT("claimQueryParameter"), ClaimQueryParameter.TrimStartAndEnd());
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("url"), Url);
  Arguments->SetStringField(TEXT("options"), NuxieWire::Json(Opts));
  Session->Call(TEXT("redeemWebClaimUrl"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieWebClaimRedemptionResult Claim;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::WebClaimRedemption(Value, Claim)) {
      Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid web claim redemption payload."));
    }
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieWebClaimRedemptionResult>::Success(Claim) : TNuxieResult<FNuxieWebClaimRedemptionResult>::Failure(Failure));
  });
}
void UNuxieSubsystem::RedeemWebClaimToken(const FString& Token, FNuxieWebClaimCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(Token)) Error = Invalid(TEXT("A nonempty claim token is required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieWebClaimRedemptionResult>::Failure(Error)); }); return; }
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("token"), Token);
  Session->Call(TEXT("redeemWebClaimToken"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieWebClaimRedemptionResult Claim;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::WebClaimRedemption(Value, Claim)) {
      Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid web claim redemption payload."));
    }
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieWebClaimRedemptionResult>::Success(Claim) : TNuxieResult<FNuxieWebClaimRedemptionResult>::Failure(Failure));
  });
}
static bool SerializeWebSessionRequest(const FNuxieWebSessionRequest& Request, NuxieWire::FObject& Out, FString& ErrorMessage) {
  const bool bHasRoute = Nonempty(Request.TargetRoute);
  const bool bHasProduct = Nonempty(Request.ProductId);
  if (!bHasRoute && !bHasProduct) {
    ErrorMessage = TEXT("Web session request requires either TargetRoute or ProductId.");
    return false;
  }
  if (bHasRoute && !Nonempty(Request.AuthoredExperienceId) && !Nonempty(Request.ExperienceId)) {
    ErrorMessage = TEXT("Web session request with TargetRoute requires AuthoredExperienceId or ExperienceId.");
    return false;
  }
  auto Obj = Args();
  if (Nonempty(Request.AuthoredExperienceId)) Obj->SetStringField(TEXT("authoredExperienceId"), Request.AuthoredExperienceId.TrimStartAndEnd());
  if (Nonempty(Request.ExperienceId)) Obj->SetStringField(TEXT("experienceId"), Request.ExperienceId.TrimStartAndEnd());
  if (Nonempty(Request.ExperienceVersionId)) Obj->SetStringField(TEXT("experienceVersionId"), Request.ExperienceVersionId.TrimStartAndEnd());
  if (bHasRoute) Obj->SetStringField(TEXT("targetRoute"), Request.TargetRoute.TrimStartAndEnd());
  if (Request.TargetParams.Num() > 0) {
    auto ParamsObj = Args();
    for (const auto& Pair : Request.TargetParams) {
      if (Pair.Key.IsEmpty()) {
        ErrorMessage = TEXT("TargetParams keys must not be empty.");
        return false;
      }
      ParamsObj->SetStringField(Pair.Key, Pair.Value);
    }
    Obj->SetObjectField(TEXT("targetParams"), ParamsObj);
  }
  if (Nonempty(Request.TargetQuery)) Obj->SetStringField(TEXT("targetQuery"), Request.TargetQuery);
  const FString StateJson = Request.PersistedState.ToJson();
  if (Request.bHasPersistedState || StateJson != TEXT("{}")) {
    auto StateObj = NuxieWire::Object(StateJson);
    if (!StateObj) {
      ErrorMessage = TEXT("PersistedState must be a valid JSON object.");
      return false;
    }
    Obj->SetObjectField(TEXT("persistedState"), StateObj);
  }
  if (bHasProduct) Obj->SetStringField(TEXT("productId"), Request.ProductId.TrimStartAndEnd());
  if (Nonempty(Request.Locale)) Obj->SetStringField(TEXT("locale"), Request.Locale.TrimStartAndEnd());
  if (Nonempty(Request.CustomerEmail)) Obj->SetStringField(TEXT("customerEmail"), Request.CustomerEmail.TrimStartAndEnd());
  Out = MoveTemp(Obj);
  return true;
}
void UNuxieSubsystem::PrepareWebSession(const FNuxieWebSessionRequest& Request, FNuxieWebSessionCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  NuxieWire::FObject Payload;
  FString ValidationError;
  FNuxieError Error;
  if (!SerializeWebSessionRequest(Request, Payload, ValidationError)) Error = Invalid(ValidationError);
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieWebSession>::Failure(Error)); }); return; }
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("request"), NuxieWire::Json(Payload));
  Session->Call(TEXT("prepareWebSession"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieWebSession WebSession;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::WebSession(Value, WebSession)) {
      Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid web session payload."));
    }
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieWebSession>::Success(WebSession) : TNuxieResult<FNuxieWebSession>::Failure(Failure));
  });
}
void UNuxieSubsystem::OpenWebSession(const FNuxieWebSessionRequest& Request, FNuxieWebSessionCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  NuxieWire::FObject Payload;
  FString ValidationError;
  FNuxieError Error;
  if (!SerializeWebSessionRequest(Request, Payload, ValidationError)) Error = Invalid(ValidationError);
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieWebSession>::Failure(Error)); }); return; }
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("request"), NuxieWire::Json(Payload));
  Session->Call(TEXT("openWebSession"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieWebSession WebSession;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::WebSession(Value, WebSession)) {
      Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid web session payload."));
    }
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieWebSession>::Success(WebSession) : TNuxieResult<FNuxieWebSession>::Failure(Failure));
  });
}
void UNuxieSubsystem::OpenWebSession(const FNuxieWebSession& WebSession, FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Nonempty(WebSession.SessionId) || !Nonempty(WebSession.SessionUrl) || WebSession.ExpiresAtMs < 0 || WebSession.ExpiresAtMs > 9007199254740991LL) {
    Fail(Completion, Invalid(TEXT("Web session requires SessionId, SessionUrl, and a valid non-negative ExpiresAtMs.")));
    return;
  }
  if (!Session) { Fail(Completion, NotConfigured()); return; }
  auto Payload = Args();
  Payload->SetStringField(TEXT("sessionId"), WebSession.SessionId);
  Payload->SetStringField(TEXT("sessionUrl"), WebSession.SessionUrl);
  Payload->SetNumberField(TEXT("expiresAtMs"), static_cast<double>(WebSession.ExpiresAtMs));
  if (WebSession.bHasPrecreatedStripeSessionId && Nonempty(WebSession.PrecreatedStripeSessionId)) {
    Payload->SetStringField(TEXT("precreatedStripeSessionId"), WebSession.PrecreatedStripeSessionId);
  }
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("webSession"), NuxieWire::Json(Payload));
  Session->Call(TEXT("openPreparedWebSession"), Arguments, false, VoidReply(MoveTemp(Completion)));
}
void UNuxieSubsystem::GetWebSessionStatus(const FString& SessionId, FNuxieWebSessionStatusCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(SessionId)) Error = Invalid(TEXT("A nonempty web session ID is required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieWebSessionStatus>::Failure(Error)); }); return; }
  const FString NormalizedId = SessionId.TrimStartAndEnd();
  auto Arguments = Args();
  Arguments->SetStringField(TEXT("sessionId"), NormalizedId);
  Session->Call(TEXT("getWebSessionStatus"), Arguments, false, [Completion, NormalizedId](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieWebSessionStatus Status;
    if (Failure.Code == ENuxieErrorCode::None && (!NuxieWire::WebSessionStatus(Value, Status) || !Status.SessionId.Equals(NormalizedId, ESearchCase::CaseSensitive))) {
      Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid web session status payload."));
    }
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieWebSessionStatus>::Success(Status) : TNuxieResult<FNuxieWebSessionStatus>::Failure(Failure));
  });
}
void UNuxieSubsystem::ReconcilePendingWebSession(FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Session) { Fail(Completion, NotConfigured()); return; }
  Session->Call(TEXT("reconcilePendingWebSession"), Args(), false, VoidReply(MoveTemp(Completion)));
}
FNuxieStatus UNuxieSubsystem::GetStatus() const { return Session ? Session->Status : FNuxieStatus(); }
FNuxieDiagnostics UNuxieSubsystem::Diagnose() const {
  FNuxieDiagnostics Report;
  Report.WrapperVersion = TEXT("0.14.0");
#if PLATFORM_IOS
  Report.Platform = TEXT("iOS");
#elif PLATFORM_ANDROID
  Report.Platform = TEXT("Android");
#else
  Report.Platform = FString(FPlatformProperties::IniPlatformName());
#endif
  Report.bNativeAvailable = FNuxieTransportRouter::NativeAvailable();
  Report.ExpectedBridgeContractVersion = 1;
  Report.BridgeContractVersion = Report.bNativeAvailable ? FNuxieTransportRouter::BridgeVersion() : 0;
  Report.bBridgeCompatible = Report.bNativeAvailable && Report.BridgeContractVersion == Report.ExpectedBridgeContractVersion;
  const FNuxieStatus CurrentStatus = GetStatus();
  Report.Status = CurrentStatus.Kind;
  Report.bConfigured = CurrentStatus.Kind == ENuxieStatusKind::Ready;
  Report.bIdentified = Session.IsValid() && Session->Identity.bIdentified;
  Report.NativeVersion = Session.IsValid() ? Session->NativeVersion : FString();
  Report.bExternalPurchaseControllerBound = PurchaseController != nullptr;
  Report.bHasActiveNativeOwner = FNuxieSession::HasNativeOwner();
  Report.bHasActiveTransportConsumers = FNuxieTransportRouter::HasActiveConsumers();
  if (const UGameInstance* GameInstance = GetGameInstance()) {
    if (const UNuxSubsystem* Standalone = GameInstance->GetSubsystem<UNuxSubsystem>()) {
      Report.ActiveStandaloneSessions = Standalone->GetActiveSessionCount();
    }
  }
  if (!Report.bNativeAvailable) {
    Report.Warnings.Add(TEXT("Native Nuxie bridge is unavailable on this platform (expected iOS or Android client)."));
  } else if (!Report.bBridgeCompatible) {
    Report.Warnings.Add(FString::Printf(
      TEXT("Native bridge contract mismatch: expected %d, found %d. Rebuild and stage matching native artifacts."),
      Report.ExpectedBridgeContractVersion,
      Report.BridgeContractVersion));
  }
  if (CurrentStatus.Kind == ENuxieStatusKind::Failed && !CurrentStatus.Error.Message.IsEmpty()) {
    Report.Warnings.Add(FString::Printf(TEXT("Last lifecycle error: %s"), *CurrentStatus.Error.Message));
  } else if (CurrentStatus.Kind == ENuxieStatusKind::Unconfigured && Report.bNativeAvailable) {
    Report.Warnings.Add(TEXT("Cloud UNuxieSubsystem is not configured yet (standalone UNuxSubsystem does not require Configure)."));
  }
  return Report;
}
FNuxieFeatureSnapshot UNuxieSubsystem::GetFeatureSnapshot() const { return Session ? Session->Features : FNuxieFeatureSnapshot(); }
FNuxieFeatureState UNuxieSubsystem::GetFeatureState(const FString& FeatureId) const {
  return GetFeatureSnapshot().Select(FeatureId);
}
void UNuxieSubsystem::InvalidateCheckout() {
  for (auto Request : Purchases) if (Request) Request->bPending = false;
  for (auto Request : Restores) if (Request) Request->bPending = false;
  Purchases.Reset(); Restores.Reset();
}
