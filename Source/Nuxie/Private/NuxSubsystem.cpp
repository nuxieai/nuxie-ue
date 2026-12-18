#include "NuxSubsystem.h"
#include "NuxJson.h"
#include "NuxieSession.h"
#include "NuxieSubsystem.h"
#include "NuxieTransportRouter.h"
#include "NuxieWire.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformProperties.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "UObject/StrongObjectPtr.h"

namespace {
constexpr double DrainingSessionTtlSeconds = 10.0;

int64 CurrentUtcEpochMs()
{
  const FDateTime Now = FDateTime::UtcNow();
  return Now.ToUnixTimestamp() * 1000LL + static_cast<int64>(Now.GetMillisecond());
}

bool TryReadExpiresAtMsFromRaw(const NuxJson::FValue* RawPayload, const TSharedPtr<FJsonObject>& FallbackPayload, int64& OutExpiresAtMs)
{
  if (RawPayload)
  {
    if (const NuxJson::FValue* Field = NuxJson::FindFieldCaseSensitive(*RawPayload, TEXT("expiresAtMs")))
    {
      if (Field->Kind == NuxJson::EKind::Number && NuxJson::TryParseStrictInt64Token(Field->StringVal, OutExpiresAtMs))
      {
        return true;
      }
      return false;
    }
  }
  const TSharedPtr<FJsonValue>* Field = FallbackPayload ? FallbackPayload->Values.Find(TEXT("expiresAtMs")) : nullptr;
  if (!Field || !Field->IsValid() || (*Field)->Type != EJson::Number) return false;
  double Num = 0.0;
  if ((*Field)->TryGetNumber(Num) && FMath::IsFinite(Num))
  {
    OutExpiresAtMs = static_cast<int64>(Num);
    return true;
  }
  return false;
}

FString StoreModeWire(ENuxStoreMode Mode)
{
  switch (Mode)
  {
    case ENuxStoreMode::Disabled: return TEXT("disabled");
    case ENuxStoreMode::Custom: return TEXT("custom");
    default: return TEXT("default");
  }
}

FString PresentationModeWire(ENuxPresentationMode Mode)
{
  switch (Mode)
  {
    case ENuxPresentationMode::InlineOnly: return TEXT("inline_only");
    case ENuxPresentationMode::NativeModals: return TEXT("native_modals");
    default: return TEXT("automatic");
  }
}

FString ColorSchemeWire(ENuxColorSchemeMode Mode)
{
  switch (Mode)
  {
    case ENuxColorSchemeMode::Light: return TEXT("light");
    case ENuxColorSchemeMode::Dark: return TEXT("dark");
    default: return TEXT("system");
  }
}

FString FailureCodeWire(ENuxFailureCode Code)
{
  switch (Code)
  {
    case ENuxFailureCode::Offline: return TEXT("offline");
    case ENuxFailureCode::Timeout: return TEXT("timeout");
    case ENuxFailureCode::Refused: return TEXT("refused");
    case ENuxFailureCode::Shape: return TEXT("shape");
    default: return TEXT("error");
  }
}

FString StoreErrorCodeWire(ENuxStoreErrorCode Code)
{
  switch (Code)
  {
    case ENuxStoreErrorCode::Offline: return TEXT("offline");
    case ENuxStoreErrorCode::Timeout: return TEXT("timeout");
    default: return TEXT("other");
  }
}

FString StoreStatusWire(ENuxStorePurchaseStatus Status)
{
  switch (Status)
  {
    case ENuxStorePurchaseStatus::Completed: return TEXT("completed");
    case ENuxStorePurchaseStatus::Canceled: return TEXT("canceled");
    case ENuxStorePurchaseStatus::Pending: return TEXT("pending");
    default: return TEXT("failed");
  }
}

FString StoreOfferKindWire(ENuxStoreOfferKind Kind)
{
  switch (Kind)
  {
    case ENuxStoreOfferKind::PayAsYouGo: return TEXT("pay_as_you_go");
    case ENuxStoreOfferKind::PayUpFront: return TEXT("pay_up_front");
    default: return TEXT("free_trial");
  }
}

bool EncodeTrustPolicy(const FNuxTrustPolicy& Policy, TSharedPtr<FJsonObject>& OutObj, FNuxieError& OutError)
{
  OutObj = MakeShared<FJsonObject>();
  switch (Policy.Kind)
  {
    case ENuxTrustPolicyKind::AppBundle:
      OutObj->SetStringField(TEXT("kind"), TEXT("app_bundle"));
      return true;
    case ENuxTrustPolicyKind::Development:
      OutObj->SetStringField(TEXT("kind"), TEXT("development"));
      OutObj->SetBoolField(TEXT("allowLoopbackHttp"), Policy.bAllowLoopbackHttp);
      return true;
    case ENuxTrustPolicyKind::UnsignedRemoteUnsafe:
      OutObj->SetStringField(TEXT("kind"), TEXT("unsigned_remote_unsafe"));
      return true;
    case ENuxTrustPolicyKind::Signed:
    {
      if (Policy.PublicKeys.Num() < 1 || Policy.PublicKeys.Num() > 16)
      {
        OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("Signed trust policy requires between 1 and 16 pinned public keys."), TEXT("invalidTrustPolicy"));
        return false;
      }
      if (Policy.BundleId.TrimStartAndEnd().IsEmpty())
      {
        OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("Signed trust policy requires a non-empty BundleId."), TEXT("invalidTrustPolicy"));
        return false;
      }
      if (Policy.bHasMinimumVersion && Policy.MinimumVersion < 1)
      {
        OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("MinimumVersion must be >= 1."), TEXT("invalidTrustPolicy"));
        return false;
      }
      if (Policy.ClockSkewToleranceMs < 0)
      {
        OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("ClockSkewToleranceMs must be >= 0."), TEXT("invalidTrustPolicy"));
        return false;
      }
      TArray<TSharedPtr<FJsonValue>> KeyArray;
      for (const auto& Key : Policy.PublicKeys)
      {
        if (Key.Key.TrimStartAndEnd().IsEmpty())
        {
          OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("Pinned public key text must not be empty."), TEXT("invalidPublicKey"));
          return false;
        }
        auto KeyObj = MakeShared<FJsonObject>();
        KeyObj->SetStringField(TEXT("key"), Key.Key);
        if (!Key.Id.TrimStartAndEnd().IsEmpty()) KeyObj->SetStringField(TEXT("id"), Key.Id);
        KeyArray.Add(MakeShared<FJsonValueObject>(KeyObj));
      }
      OutObj->SetStringField(TEXT("kind"), TEXT("signed"));
      OutObj->SetArrayField(TEXT("publicKeys"), KeyArray);
      OutObj->SetStringField(TEXT("bundleId"), Policy.BundleId);
      OutObj->SetBoolField(TEXT("enforceExpiration"), Policy.bEnforceExpiration);
      OutObj->SetNumberField(TEXT("clockSkewToleranceMs"), static_cast<double>(Policy.ClockSkewToleranceMs));
      OutObj->SetBoolField(TEXT("enforceMonotonicVersion"), Policy.bEnforceMonotonicVersion);
      if (Policy.bHasMinimumVersion) OutObj->SetField(TEXT("minimumVersion"), MakeShared<FJsonValueNumberString>(LexToString(Policy.MinimumVersion)));
      if (!Policy.WatermarkStoragePath.IsEmpty()) OutObj->SetStringField(TEXT("watermarkStoragePath"), Policy.WatermarkStoragePath);
      if (!Policy.AntiRollbackTrustDomain.IsEmpty()) OutObj->SetStringField(TEXT("antiRollbackTrustDomain"), Policy.AntiRollbackTrustDomain);
      return true;
    }
  }
  OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("Unsupported trust policy kind."), TEXT("invalidTrustPolicy"));
  return false;
}

bool EncodeSource(const FNuxSource& Source, TSharedPtr<FJsonObject>& OutObj, FNuxieError& OutError)
{
  const FString TrimmedLocation = Source.Location.TrimStartAndEnd();
  if (TrimmedLocation.IsEmpty())
  {
    OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("NuxSource location must not be empty."), TEXT("invalidArgument"));
    return false;
  }
  if (Source.Kind == ENuxSourceKind::AppBundle && Source.Trust.Kind != ENuxTrustPolicyKind::AppBundle)
  {
    OutError = NuxieWire::Error(
      ENuxieErrorCode::InvalidArgument,
      TEXT("AppBundle sources only support ENuxTrustPolicyKind::AppBundle trust policy."),
      TEXT("invalidTrustPolicy"));
    return false;
  }
  TSharedPtr<FJsonObject> TrustObj;
  if (!EncodeTrustPolicy(Source.Trust, TrustObj, OutError)) return false;

  OutObj = MakeShared<FJsonObject>();
  switch (Source.Kind)
  {
    case ENuxSourceKind::AppBundle:
      OutObj->SetStringField(TEXT("kind"), TEXT("app_bundle"));
      OutObj->SetStringField(TEXT("name"), TrimmedLocation);
      OutObj->SetObjectField(TEXT("trust"), TrustObj);
      return true;
    case ENuxSourceKind::Directory:
      OutObj->SetStringField(TEXT("kind"), TEXT("directory"));
      OutObj->SetStringField(TEXT("path"), TrimmedLocation);
      OutObj->SetObjectField(TEXT("trust"), TrustObj);
      return true;
    case ENuxSourceKind::Archive:
      OutObj->SetStringField(TEXT("kind"), TEXT("archive"));
      OutObj->SetStringField(TEXT("path"), TrimmedLocation);
      OutObj->SetObjectField(TEXT("trust"), TrustObj);
      return true;
    case ENuxSourceKind::Remote:
    {
      const bool bHttp = TrimmedLocation.StartsWith(TEXT("https://"), ESearchCase::IgnoreCase)
        || TrimmedLocation.StartsWith(TEXT("http://"), ESearchCase::IgnoreCase);
      if (!bHttp)
      {
        OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("Remote NuxSource URL must use http or https."), TEXT("invalidURL"));
        return false;
      }
      FString CacheWire = TEXT("cache_first_then_refresh");
      if (Source.CachePolicy == ENuxCachePolicy::NetworkFirstWithFallback) CacheWire = TEXT("network_first_with_fallback");
      else if (Source.CachePolicy == ENuxCachePolicy::CacheOnly) CacheWire = TEXT("cache_only");
      OutObj->SetStringField(TEXT("kind"), TEXT("remote"));
      OutObj->SetStringField(TEXT("url"), TrimmedLocation);
      OutObj->SetObjectField(TEXT("trust"), TrustObj);
      OutObj->SetStringField(TEXT("cachePolicy"), CacheWire);
      return true;
    }
  }
  OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("Unsupported NuxSource kind."), TEXT("invalidArgument"));
  return false;
}

bool EncodeValueMapJson(const TMap<FString, FNuxValue>& Values, FString& OutJson, FNuxieError& OutError)
{
  OutJson = TEXT("{");
  bool bFirst = true;
  for (const auto& Pair : Values)
  {
    FString Canonical;
    FString ValidationError;
    if (!NuxJson::ParseAndNormalizeTaggedJson(Pair.Value.ToTaggedJson(), Canonical, ValidationError))
    {
      OutError = NuxieWire::Error(ENuxieErrorCode::InvalidArgument, ValidationError, TEXT("invalidValue"));
      return false;
    }
    if (!bFirst) OutJson.AppendChar(TEXT(','));
    bFirst = false;
    NuxJson::AppendEscapedString(OutJson, Pair.Key);
    OutJson.AppendChar(TEXT(':'));
    OutJson.Append(Canonical);
  }
  OutJson.AppendChar(TEXT('}'));
  return true;
}

TArray<TSharedPtr<FJsonValue>> EncodeExternKeys(const TArray<FNuxExternKey>& Keys, const TMap<FNuxExternKey, FNuxExternCallback>& CppHandlers)
{
  TSet<FNuxExternKey> Unique;
  for (const auto& Key : Keys)
  {
    if (!Key.Name.TrimStartAndEnd().IsEmpty()) Unique.Add(FNuxExternKey(Key.Name, Key.Library));
  }
  for (const auto& Pair : CppHandlers)
  {
    if (!Pair.Key.Name.TrimStartAndEnd().IsEmpty()) Unique.Add(FNuxExternKey(Pair.Key.Name, Pair.Key.Library));
  }
  TArray<TSharedPtr<FJsonValue>> Array;
  for (const auto& Key : Unique)
  {
    auto Obj = MakeShared<FJsonObject>();
    Obj->SetStringField(TEXT("name"), Key.Name);
    if (!Key.Library.IsEmpty()) Obj->SetStringField(TEXT("library"), Key.Library);
    Array.Add(MakeShared<FJsonValueObject>(Obj));
  }
  return Array;
}

FString EncodeExternFailureJson(ENuxFailureCode Code, const FString& Reason, const FString& Message)
{
  FString Out = TEXT("{\"kind\":\"failure\",\"code\":");
  NuxJson::AppendEscapedString(Out, FailureCodeWire(Code));
  Out.Append(TEXT(",\"reason\":"));
  NuxJson::AppendEscapedString(Out, Reason.IsEmpty() ? TEXT("extern_failed") : Reason);
  Out.Append(TEXT(",\"message\":"));
  NuxJson::AppendEscapedString(Out, Message.IsEmpty() ? TEXT("Unreal extern handler failed.") : Message);
  Out.AppendChar(TEXT('}'));
  return Out;
}

FString EncodeExternResultJson(const FNuxCallResult& Result)
{
  switch (Result.Kind)
  {
    case ENuxCallResultKind::Ok:
    {
      if (!Result.bHasValue)
      {
        return TEXT("{\"kind\":\"ok\"}");
      }
      FString Canonical;
      FString Error;
      if (!NuxJson::ParseAndNormalizeTaggedJson(Result.Value.ToTaggedJson(), Canonical, Error))
      {
        return EncodeExternFailureJson(ENuxFailureCode::Shape, TEXT("invalid_value"), Error);
      }
      return TEXT("{\"kind\":\"ok\",\"value\":") + Canonical + TEXT("}");
    }
    case ENuxCallResultKind::Fields:
    {
      FString Out = TEXT("{\"kind\":\"fields\",\"fields\":[");
      for (int32 i = 0; i < Result.FieldValues.Num(); ++i)
      {
        FString Canonical;
        FString Error;
        if (!NuxJson::ParseAndNormalizeTaggedJson(Result.FieldValues[i].ToTaggedJson(), Canonical, Error))
        {
          return EncodeExternFailureJson(ENuxFailureCode::Shape, TEXT("invalid_value"), Error);
        }
        if (i > 0) Out.AppendChar(TEXT(','));
        Out.Append(Canonical);
      }
      Out.Append(TEXT("]}"));
      return Out;
    }
    default:
      return EncodeExternFailureJson(Result.FailureCode, Result.Reason, Result.Message);
  }
}

TSharedPtr<FJsonObject> EncodeStoreProduct(const FNuxStoreProduct& Product)
{
  auto Obj = MakeShared<FJsonObject>();
  Obj->SetStringField(TEXT("id"), Product.Id);
  Obj->SetStringField(TEXT("title"), Product.Title);
  Obj->SetStringField(TEXT("price"), Product.Price);
  Obj->SetStringField(TEXT("period"), Product.Period);
  Obj->SetBoolField(TEXT("owned"), Product.bOwned);
  if (!Product.PerMonth.IsEmpty()) Obj->SetStringField(TEXT("perMonth"), Product.PerMonth);
  if (Product.bHasOffer)
  {
    auto OfferObj = MakeShared<FJsonObject>();
    OfferObj->SetStringField(TEXT("kind"), StoreOfferKindWire(Product.Offer.Kind));
    OfferObj->SetBoolField(TEXT("eligible"), Product.Offer.bEligible);
    if (!Product.Offer.Price.IsEmpty()) OfferObj->SetStringField(TEXT("price"), Product.Offer.Price);
    if (!Product.Offer.Period.IsEmpty()) OfferObj->SetStringField(TEXT("period"), Product.Offer.Period);
    if (Product.Offer.bHasUnits) OfferObj->SetNumberField(TEXT("units"), Product.Offer.Units);
    if (Product.Offer.bHasPeriods) OfferObj->SetNumberField(TEXT("periods"), Product.Offer.Periods);
    Obj->SetObjectField(TEXT("offer"), OfferObj);
  }
  return Obj;
}
} // namespace

void UNuxSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
  Super::Initialize(Collection);
  bDeinitializing = false;
  Lifetime = MakeShared<bool>(true);
}

bool UNuxSubsystem::IsShuttingDown() const
{
  return bDeinitializing || !Lifetime || !*Lifetime;
}

void UNuxSubsystem::Deinitialize()
{
  bDeinitializing = true;
  if (Lifetime) *Lifetime = false;
  if (MaintenanceTicker.IsValid())
  {
    FTSTicker::GetCoreTicker().RemoveTicker(MaintenanceTicker);
    MaintenanceTicker.Reset();
  }
  if (bAttached)
  {
    // Notify native standalone bridge to cancel pending callbacks and release
    // session handles without retiring checkpoints or affecting cloud sessions.
    const FString DetachId = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
    auto Envelope = MakeShared<FJsonObject>();
    Envelope->SetStringField(TEXT("requestId"), DetachId);
    Envelope->SetStringField(TEXT("method"), TEXT("nuxDetach"));
    Envelope->SetObjectField(TEXT("arguments"), MakeShared<FJsonObject>());
    FNuxieTransportRouter::SubmitStandalone(this, DetachId, NuxieWire::Json(Envelope));
    FNuxieTransportRouter::DetachStandalone(this);
    bAttached = false;
  }
  PendingReplies.Empty();
  for (auto& Pair : PendingRequests)
  {
    if (auto* Ext = Cast<UNuxExternRequest>(Pair.Value.Get())) Ext->bPending = false;
    else if (auto* Prod = Cast<UNuxStoreProductRequest>(Pair.Value.Get())) Prod->bPending = false;
    else if (auto* Has = Cast<UNuxStoreHasRequest>(Pair.Value.Get())) Has->bPending = false;
    else if (auto* Status = Cast<UNuxStoreStatusRequest>(Pair.Value.Get())) Status->bPending = false;
  }
  PendingRequests.Empty();
  PendingRequestMetas.Empty();

  // Snapshot and clear all session state before broadcasting outcomes so
  // outcome listeners cannot observe stale containers or mutate ActiveHandles.
  TArray<TObjectPtr<UNuxPresentationHandle>> HandlesToFinish;
  HandlesToFinish.Reserve(ActiveHandles.Num());
  for (auto& Pair : ActiveHandles)
  {
    if (Pair.Value) HandlesToFinish.Add(Pair.Value);
  }
  ActiveHandles.Empty();
  PendingPresentHandles.Empty();
  Sessions.Empty();
  DrainingSessions.Empty();
  DrainingDeadlines.Empty();
  DrainingOrder.Empty();
  SessionExternHandlers.Empty();
  DrainingExternHandlers.Empty();
  SessionStoreDelegates.Empty();

  for (TObjectPtr<UNuxPresentationHandle>& Handle : HandlesToFinish)
  {
    if (Handle && !Handle->bHasOutcome)
    {
      Handle->bHasOutcome = true;
      Handle->Outcome = FNuxOutcome::Dismissed(TEXT("runtime_detached"));
      Handle->OnOutcome.Broadcast(Handle->Outcome);
    }
  }
  Super::Deinitialize();
}

bool UNuxSubsystem::EnsureAttached(FNuxieError& OutError)
{
  check(IsInGameThread());
  if (IsShuttingDown())
  {
    OutError = NuxieWire::Error(ENuxieErrorCode::SDKShutdown, TEXT("Standalone Nux subsystem is shutting down."));
    return false;
  }
  if (bAttached) return true;
  TWeakObjectPtr<UNuxSubsystem> Weak(this);
  const ENuxieStandaloneAttachResult AttachResult = FNuxieTransportRouter::AttachStandalone(
    this,
    [Weak](const FString& Id, TSharedPtr<FJsonObject> Value, FNuxieError Error) {
      if (Weak.IsValid()) Weak->HandleReply(Id, Value, MoveTemp(Error));
    },
    [Weak](const TSharedPtr<FJsonObject>& Envelope, const FString& RawEnvelopeJson) {
      if (Weak.IsValid()) Weak->HandleEvent(Envelope, RawEnvelopeJson);
    });
  if (AttachResult == ENuxieStandaloneAttachResult::AlreadyOwned)
  {
    OutError = NuxieWire::Error(ENuxieErrorCode::SessionInUse, TEXT("Another game instance already owns the standalone Nux bridge."));
    return false;
  }
  if (AttachResult == ENuxieStandaloneAttachResult::IncompatibleBridge)
  {
    OutError = NuxieWire::Error(
      ENuxieErrorCode::IncompatibleBridge,
      TEXT("Rebuild the app with the matching Nuxie native bridge."),
      TEXT("incompatibleBridge"));
    return false;
  }
  bAttached = true;
  return true;
}

void UNuxSubsystem::EnsureMaintenanceTicker()
{
  if (MaintenanceTicker.IsValid() || (PendingReplies.IsEmpty() && PendingRequestMetas.IsEmpty() && DrainingDeadlines.IsEmpty())) return;
  TWeakObjectPtr<UNuxSubsystem> Weak(this);
  MaintenanceTicker = FTSTicker::GetCoreTicker().AddTicker(
    FTickerDelegate::CreateLambda([Weak](float DeltaTime) {
      return Weak.IsValid() ? Weak->TickMaintenance(DeltaTime) : false;
    }),
    1.0f);
}

void UNuxSubsystem::PruneDrainingSessions(double NowSeconds)
{
  TArray<FString> Expired;
  for (const auto& Pair : DrainingDeadlines)
  {
    if (NowSeconds >= Pair.Value)
    {
      Expired.Add(Pair.Key);
    }
  }
  for (const FString& SessionId : Expired)
  {
    DrainingDeadlines.Remove(SessionId);
    DrainingOrder.Remove(SessionId);
    DrainingSessions.Remove(SessionId);
    DrainingExternHandlers.Remove(SessionId);
  }
}

bool UNuxSubsystem::IsRequestPending(const FString& RequestId) const
{
  if (IsShuttingDown()) return false;
  const FPendingRequestMeta* Meta = PendingRequestMetas.Find(RequestId);
  if (!Meta) return false;
  if (Meta->ExpiresAtUtcMs > 0)
  {
    return CurrentUtcEpochMs() < Meta->ExpiresAtUtcMs;
  }
  return Meta->FallbackDeadlineSeconds <= 0.0 || FPlatformTime::Seconds() < Meta->FallbackDeadlineSeconds;
}

bool UNuxSubsystem::ValidatePendingRequestForCompletion(const FString& RequestId)
{
  if (IsShuttingDown()) return false;
  const FPendingRequestMeta* Meta = PendingRequestMetas.Find(RequestId);
  if (!Meta) return false;
  const bool bExpired = Meta->ExpiresAtUtcMs > 0
    ? (CurrentUtcEpochMs() >= Meta->ExpiresAtUtcMs)
    : (Meta->FallbackDeadlineSeconds > 0.0 && FPlatformTime::Seconds() >= Meta->FallbackDeadlineSeconds);
  if (bExpired)
  {
    InvalidatePendingRequest(RequestId);
    return false;
  }
  return true;
}

bool UNuxSubsystem::TickMaintenance(float)
{
  const double NowSeconds = FPlatformTime::Seconds();
  const int64 NowUtcMs = CurrentUtcEpochMs();

  TArray<FString> ExpiredReplies;
  for (const auto& Pair : PendingReplies)
  {
    if (Pair.Value.DeadlineSeconds > 0.0 && NowSeconds >= Pair.Value.DeadlineSeconds)
    {
      ExpiredReplies.Add(Pair.Key);
    }
  }
  for (const FString& RequestId : ExpiredReplies)
  {
    FPendingReply Entry;
    if (PendingReplies.RemoveAndCopyValue(RequestId, Entry))
    {
      FNuxieTransportRouter::CancelStandaloneRequest(this, RequestId);
      if (Entry.Callback)
      {
        Entry.Callback(nullptr, NuxieWire::Error(ENuxieErrorCode::OperationTimeout, TEXT("Standalone native request timed out.")));
      }
    }
  }

  TArray<FString> ExpiredRequests;
  for (const auto& Pair : PendingRequestMetas)
  {
    const bool bExpired = Pair.Value.ExpiresAtUtcMs > 0
      ? (NowUtcMs >= Pair.Value.ExpiresAtUtcMs)
      : (Pair.Value.FallbackDeadlineSeconds > 0.0 && NowSeconds >= Pair.Value.FallbackDeadlineSeconds);
    if (bExpired)
    {
      ExpiredRequests.Add(Pair.Key);
    }
  }
  for (const FString& RequestId : ExpiredRequests)
  {
    InvalidatePendingRequest(RequestId);
  }

  PruneDrainingSessions(NowSeconds);

  if (PendingReplies.IsEmpty() && PendingRequestMetas.IsEmpty() && DrainingDeadlines.IsEmpty())
  {
    MaintenanceTicker.Reset();
    return false;
  }
  return true;
}

void UNuxSubsystem::InvalidatePendingRequest(const FString& RequestId)
{
  PendingRequestMetas.Remove(RequestId);
  TObjectPtr<UObject> Obj;
  if (PendingRequests.RemoveAndCopyValue(RequestId, Obj))
  {
    if (auto* Ext = Cast<UNuxExternRequest>(Obj.Get())) Ext->bPending = false;
    else if (auto* Prod = Cast<UNuxStoreProductRequest>(Obj.Get())) Prod->bPending = false;
    else if (auto* Has = Cast<UNuxStoreHasRequest>(Obj.Get())) Has->bPending = false;
    else if (auto* Status = Cast<UNuxStoreStatusRequest>(Obj.Get())) Status->bPending = false;
  }
}

void UNuxSubsystem::InvalidateSessionPendingRequests(const FString& SessionId)
{
  TArray<FString> Matched;
  for (const auto& Pair : PendingRequestMetas)
  {
    if (Pair.Value.SessionId.Equals(SessionId, ESearchCase::CaseSensitive))
    {
      Matched.Add(Pair.Key);
    }
  }
  for (const FString& RequestId : Matched)
  {
    InvalidatePendingRequest(RequestId);
  }
}

void UNuxSubsystem::NotifyControlError(const FString& SessionId, const FNuxieError& Error)
{
  if (TObjectPtr<UNuxPresentationHandle>* Handle = ActiveHandles.Find(SessionId); Handle && *Handle)
  {
    (*Handle)->OnControlError.Broadcast(Error);
  }
}

bool UNuxSubsystem::Submit(const FString& Method, TSharedPtr<FJsonObject> Arguments, FReplyCallback Reply, double TimeoutSeconds)
{
  FNuxieError AttachError;
  if (!EnsureAttached(AttachError))
  {
    if (Reply)
    {
      TWeakPtr<bool> WeakLife(Lifetime);
      FNuxieSession::Defer([WeakLife, Reply = MoveTemp(Reply), AttachError = MoveTemp(AttachError)]() mutable {
        auto Active = WeakLife.Pin();
        if (!Active || !*Active) return;
        Reply(nullptr, MoveTemp(AttachError));
      });
    }
    return false;
  }
  const FString Id = FGuid::NewGuid().ToString(EGuidFormats::DigitsWithHyphens);
  auto Envelope = MakeShared<FJsonObject>();
  Envelope->SetStringField(TEXT("requestId"), Id);
  Envelope->SetStringField(TEXT("method"), Method);
  Envelope->SetObjectField(TEXT("arguments"), Arguments ? Arguments : MakeShared<FJsonObject>());
  if (Reply)
  {
    FPendingReply Entry;
    Entry.Callback = MoveTemp(Reply);
    Entry.DeadlineSeconds = TimeoutSeconds > 0.0 ? FPlatformTime::Seconds() + TimeoutSeconds : 0.0;
    PendingReplies.Add(Id, MoveTemp(Entry));
  }
  if (!FNuxieTransportRouter::SubmitStandalone(this, Id, NuxieWire::Json(Envelope)))
  {
    FPendingReply Removed;
    if (PendingReplies.RemoveAndCopyValue(Id, Removed) && Removed.Callback)
    {
      TWeakPtr<bool> WeakLife(Lifetime);
      FNuxieSession::Defer([WeakLife, Callback = MoveTemp(Removed.Callback)]() mutable {
        auto Active = WeakLife.Pin();
        if (!Active || !*Active) return;
        Callback(nullptr, NuxieWire::Error(ENuxieErrorCode::NativeError, TEXT("Native standalone dispatch failed.")));
      });
    }
    return false;
  }
  EnsureMaintenanceTicker();
  return true;
}

void UNuxSubsystem::HandleReply(const FString& RequestId, TSharedPtr<FJsonObject> Value, FNuxieError Error)
{
  FPendingReply Entry;
  if (PendingReplies.RemoveAndCopyValue(RequestId, Entry) && Entry.Callback)
  {
    Entry.Callback(Value, MoveTemp(Error));
  }
}

void UNuxSubsystem::Preload(const FNuxSource& Source, FNuxieCompletion Completion)
{
  check(IsInGameThread());
  if (IsShuttingDown())
  {
    FNuxieSession::Defer([Completion]() {
      FNuxieResult Res;
      Res.Error = NuxieWire::Error(ENuxieErrorCode::SDKShutdown, TEXT("Standalone Nux subsystem is shutting down."));
      Completion.ExecuteIfBound(Res);
    });
    return;
  }
  TWeakPtr<bool> WeakLife(Lifetime);
  if (!FNuxieTransportRouter::NativeAvailable())
  {
    FNuxieSession::Defer([WeakLife, Completion]() {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active) return;
      FNuxieResult Res;
      Res.Error = NuxieWire::Error(ENuxieErrorCode::UnsupportedPlatform, TEXT("Standalone Nux supports Unreal iOS and Android clients."));
      Completion.ExecuteIfBound(Res);
    });
    return;
  }
  TSharedPtr<FJsonObject> SourceObj;
  FNuxieError ValidationError;
  if (!EncodeSource(Source, SourceObj, ValidationError))
  {
    FNuxieSession::Defer([WeakLife, Completion, ValidationError]() {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active) return;
      FNuxieResult Res;
      Res.Error = ValidationError;
      Completion.ExecuteIfBound(Res);
    });
    return;
  }
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("sourceJson"), NuxieWire::Json(SourceObj));
  Submit(TEXT("nuxPreload"), Args, [WeakLife, Completion](TSharedPtr<FJsonObject>, FNuxieError Error) {
    auto Active = WeakLife.Pin();
    if (!Active || !*Active) return;
    FNuxieResult Res;
    Res.Error = MoveTemp(Error);
    Completion.ExecuteIfBound(Res);
  });
}

void UNuxSubsystem::Present(const FNuxSource& Source, const FNuxConfiguration& Configuration, FNuxPresentCompletion Completion)
{
  check(IsInGameThread());
  if (IsShuttingDown())
  {
    FNuxieSession::Defer([Completion]() {
      Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Failure(
        NuxieWire::Error(ENuxieErrorCode::SDKShutdown, TEXT("Standalone Nux subsystem is shutting down."))));
    });
    return;
  }
  TWeakPtr<bool> WeakLife(Lifetime);
  if (!FNuxieTransportRouter::NativeAvailable())
  {
    FNuxieSession::Defer([WeakLife, Completion]() {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active) return;
      Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Failure(
        NuxieWire::Error(ENuxieErrorCode::UnsupportedPlatform, TEXT("Standalone Nux supports Unreal iOS and Android clients."))));
    });
    return;
  }

  if (Configuration.PresentationMode == ENuxPresentationMode::InlineOnly)
  {
    FNuxieSession::Defer([WeakLife, Completion]() {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active) return;
      Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Failure(
        NuxieWire::Error(
          ENuxieErrorCode::InvalidArgument,
          TEXT("Unreal standalone Nux only supports modal presentation (Automatic or NativeModals)."),
          TEXT("unsupportedOperation"))));
    });
    return;
  }

  TSharedPtr<FJsonObject> SourceObj;
  FString ResourcesJson;
  FString StartArgsJson;
  FNuxieError ValidationError;
  if (!EncodeSource(Source, SourceObj, ValidationError)
    || !EncodeValueMapJson(Configuration.Resources, ResourcesJson, ValidationError)
    || !EncodeValueMapJson(Configuration.StartArguments, StartArgsJson, ValidationError))
  {
    FNuxieSession::Defer([WeakLife, Completion, ValidationError]() {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active) return;
      Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Failure(ValidationError));
    });
    return;
  }

  if (Configuration.StoreMode == ENuxStoreMode::Custom
    && (!Configuration.StoreDelegate || !Configuration.StoreDelegate->GetClass()->ImplementsInterface(UNuxStoreDelegate::StaticClass())))
  {
    FNuxieSession::Defer([WeakLife, Completion]() {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active) return;
      Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Failure(
        NuxieWire::Error(ENuxieErrorCode::InvalidArgument, TEXT("Custom StoreMode requires a StoreDelegate implementing INuxStoreDelegate."))));
    });
    return;
  }

  FNuxieError AttachError;
  if (!EnsureAttached(AttachError))
  {
    FNuxieSession::Defer([WeakLife, Completion, AttachError = MoveTemp(AttachError)]() mutable {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active) return;
      Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Failure(MoveTemp(AttachError)));
    });
    return;
  }

  const FString SessionId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
  const FString SendKeysJson = NuxieWire::JsonValue(MakeShared<FJsonValueArray>(EncodeExternKeys(Configuration.SendKeys, Configuration.CppSendHandlers)));
  const FString SourceKeysJson = NuxieWire::JsonValue(MakeShared<FJsonValueArray>(EncodeExternKeys(Configuration.SourceKeys, Configuration.CppSourceHandlers)));

  // Assemble startPayloadJson directly so validated FNuxValue resources and
  // startArguments preserve lossless 64-bit ints and case-distinct record keys.
  FString StartPayloadJson = TEXT("{\"sessionId\":");
  NuxJson::AppendEscapedString(StartPayloadJson, SessionId);
  StartPayloadJson.Append(TEXT(",\"source\":"));
  StartPayloadJson.Append(NuxieWire::Json(SourceObj));
  StartPayloadJson.Append(TEXT(",\"resources\":"));
  StartPayloadJson.Append(ResourcesJson);
  StartPayloadJson.Append(TEXT(",\"startArguments\":"));
  StartPayloadJson.Append(StartArgsJson);
  StartPayloadJson.Append(TEXT(",\"presentationMode\":"));
  NuxJson::AppendEscapedString(StartPayloadJson, PresentationModeWire(Configuration.PresentationMode));
  StartPayloadJson.Append(TEXT(",\"colorScheme\":"));
  NuxJson::AppendEscapedString(StartPayloadJson, ColorSchemeWire(Configuration.ColorScheme));
  StartPayloadJson.Append(TEXT(",\"useDefaultAppAdapter\":"));
  StartPayloadJson.Append(Configuration.bUseDefaultAppAdapter ? TEXT("true") : TEXT("false"));
  StartPayloadJson.Append(TEXT(",\"storeMode\":"));
  NuxJson::AppendEscapedString(StartPayloadJson, StoreModeWire(Configuration.StoreMode));
  StartPayloadJson.Append(TEXT(",\"sendKeys\":"));
  StartPayloadJson.Append(SendKeysJson.IsEmpty() ? TEXT("[]") : SendKeysJson);
  StartPayloadJson.Append(TEXT(",\"sourceKeys\":"));
  StartPayloadJson.Append(SourceKeysJson.IsEmpty() ? TEXT("[]") : SourceKeysJson);
  if (!Configuration.StartEvent.IsEmpty())
  {
    StartPayloadJson.Append(TEXT(",\"startEvent\":"));
    NuxJson::AppendEscapedString(StartPayloadJson, Configuration.StartEvent);
  }
  if (!Configuration.PersistencePath.IsEmpty())
  {
    StartPayloadJson.Append(TEXT(",\"persistencePath\":"));
    NuxJson::AppendEscapedString(StartPayloadJson, Configuration.PersistencePath);
  }
  StartPayloadJson.AppendChar(TEXT('}'));

  UNuxPresentationHandle* Handle = NewObject<UNuxPresentationHandle>(this);
  Handle->SessionId = SessionId;
  Handle->Subsystem = this;
  ActiveHandles.Add(SessionId, Handle);
  PendingPresentHandles.Add(SessionId, Handle);

  FSessionState State;
  State.CppSendHandlers = Configuration.CppSendHandlers;
  State.CppSourceHandlers = Configuration.CppSourceHandlers;
  State.bHasSendKeys = (Configuration.SendKeys.Num() > 0 || Configuration.CppSendHandlers.Num() > 0 || Configuration.ExternHandler != nullptr);
  State.bUseDefaultAppAdapter = Configuration.bUseDefaultAppAdapter;
  State.StoreMode = Configuration.StoreMode;
  Sessions.Add(SessionId, MoveTemp(State));
  if (Configuration.ExternHandler) SessionExternHandlers.Add(SessionId, Configuration.ExternHandler);
  if (Configuration.StoreDelegate) SessionStoreDelegates.Add(SessionId, Configuration.StoreDelegate);

  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("startPayloadJson"), StartPayloadJson);
  TWeakObjectPtr<UNuxSubsystem> WeakSelf(this);
  Submit(TEXT("nuxPresent"), Args, [WeakSelf, WeakLife, SessionId, Completion](TSharedPtr<FJsonObject>, FNuxieError Error) {
    auto Active = WeakLife.Pin();
    if (!Active || !*Active || !WeakSelf.IsValid()) return;
    TObjectPtr<UNuxPresentationHandle> PendingHandle;
    WeakSelf->PendingPresentHandles.RemoveAndCopyValue(SessionId, PendingHandle);
    if (Error.Code != ENuxieErrorCode::None)
    {
      if (Error.Code == ENuxieErrorCode::OperationTimeout)
      {
        // Reconcile any delayed native presentation so a timed-out present
        // never leaves an orphaned modal on screen with no Unreal handle.
        auto DismissArgs = MakeShared<FJsonObject>();
        DismissArgs->SetStringField(TEXT("sessionId"), SessionId);
        DismissArgs->SetStringField(TEXT("reason"), TEXT("present_timeout"));
        WeakSelf->Submit(TEXT("nuxDismiss"), DismissArgs, {});
      }
      WeakSelf->ActiveHandles.Remove(SessionId);
      WeakSelf->Sessions.Remove(SessionId);
      WeakSelf->SessionExternHandlers.Remove(SessionId);
      WeakSelf->SessionStoreDelegates.Remove(SessionId);
      Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Failure(MoveTemp(Error)));
      return;
    }
    UNuxPresentationHandle* Resolved = PendingHandle.Get();
    if (!Resolved)
    {
      if (TObjectPtr<UNuxPresentationHandle>* Found = WeakSelf->ActiveHandles.Find(SessionId))
      {
        Resolved = Found->Get();
      }
    }
    Completion.ExecuteIfBound(TNuxieResult<UNuxPresentationHandle*>::Success(Resolved));
  });
}

void UNuxSubsystem::UpdateSessionResources(const FString& SessionId, const TMap<FString, FNuxValue>& Resources)
{
  if (IsShuttingDown() || !Sessions.Contains(SessionId) || Resources.IsEmpty()) return;
  FString ResourcesJson;
  FNuxieError ValidationError;
  if (!EncodeValueMapJson(Resources, ResourcesJson, ValidationError))
  {
    NotifyControlError(SessionId, ValidationError);
    return;
  }
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("sessionId"), SessionId);
  Args->SetStringField(TEXT("resourcesJson"), ResourcesJson);
  TWeakObjectPtr<UNuxSubsystem> WeakSelf(this);
  TWeakPtr<bool> WeakLife(Lifetime);
  Submit(TEXT("nuxUpdateResources"), Args, [WeakSelf, WeakLife, SessionId](TSharedPtr<FJsonObject>, FNuxieError Error) {
    auto Active = WeakLife.Pin();
    if (!Active || !*Active || !WeakSelf.IsValid() || Error.Code == ENuxieErrorCode::None) return;
    WeakSelf->NotifyControlError(SessionId, Error);
  });
}

void UNuxSubsystem::SetSessionColorScheme(const FString& SessionId, ENuxColorSchemeMode ColorScheme)
{
  if (IsShuttingDown() || !Sessions.Contains(SessionId)) return;
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("sessionId"), SessionId);
  Args->SetStringField(TEXT("colorScheme"), ColorSchemeWire(ColorScheme));
  TWeakObjectPtr<UNuxSubsystem> WeakSelf(this);
  TWeakPtr<bool> WeakLife(Lifetime);
  Submit(TEXT("nuxSetColorScheme"), Args, [WeakSelf, WeakLife, SessionId](TSharedPtr<FJsonObject>, FNuxieError Error) {
    auto Active = WeakLife.Pin();
    if (!Active || !*Active || !WeakSelf.IsValid() || Error.Code == ENuxieErrorCode::None) return;
    WeakSelf->NotifyControlError(SessionId, Error);
  });
}

void UNuxSubsystem::DismissSession(const FString& SessionId, const FString& Reason)
{
  if (IsShuttingDown() || !Sessions.Contains(SessionId)) return;
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("sessionId"), SessionId);
  if (!Reason.IsEmpty()) Args->SetStringField(TEXT("reason"), Reason);
  TWeakObjectPtr<UNuxSubsystem> WeakSelf(this);
  TWeakPtr<bool> WeakLife(Lifetime);
  Submit(TEXT("nuxDismiss"), Args, [WeakSelf, WeakLife, SessionId](TSharedPtr<FJsonObject>, FNuxieError Error) {
    auto Active = WeakLife.Pin();
    if (!Active || !*Active || !WeakSelf.IsValid() || Error.Code == ENuxieErrorCode::None) return;
    WeakSelf->NotifyControlError(SessionId, Error);
  });
}

void UNuxSubsystem::UpdateSessionHandlers(
  const FString& SessionId,
  const TArray<FNuxExternKey>& SendKeys,
  const TArray<FNuxExternKey>& SourceKeys,
  const TMap<FNuxExternKey, FNuxExternCallback>& CppSendHandlers,
  const TMap<FNuxExternKey, FNuxExternCallback>& CppSourceHandlers,
  UObject* ExternHandler,
  TOptional<bool> bUseDefaultAppAdapter,
  TOptional<ENuxStoreMode> StoreMode,
  UObject* StoreDelegate)
{
  if (IsShuttingDown()) return;
  FSessionState* State = Sessions.Find(SessionId);
  if (!State) return;
  const bool NextUseDefaultAppAdapter = bUseDefaultAppAdapter.IsSet()
    ? bUseDefaultAppAdapter.GetValue()
    : State->bUseDefaultAppAdapter;
  const ENuxStoreMode NextStoreMode = StoreMode.IsSet()
    ? StoreMode.GetValue()
    : State->StoreMode;
  const bool NextHasSendKeys = (SendKeys.Num() > 0 || CppSendHandlers.Num() > 0 || ExternHandler != nullptr);

  auto HandlersObj = MakeShared<FJsonObject>();
  HandlersObj->SetArrayField(TEXT("sendKeys"), EncodeExternKeys(SendKeys, CppSendHandlers));
  HandlersObj->SetArrayField(TEXT("sourceKeys"), EncodeExternKeys(SourceKeys, CppSourceHandlers));
  HandlersObj->SetBoolField(TEXT("useDefaultAppAdapter"), NextUseDefaultAppAdapter);
  HandlersObj->SetStringField(TEXT("storeMode"), StoreModeWire(NextStoreMode));

  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("sessionId"), SessionId);
  Args->SetStringField(TEXT("handlersJson"), NuxieWire::Json(HandlersObj));

  TWeakObjectPtr<UNuxSubsystem> WeakSelf(this);
  TWeakPtr<bool> WeakLife(Lifetime);
  // Keep replacement UObjects strongly referenced until native acknowledges or
  // the subsystem tears down (clearing PendingReplies), preventing GC loss.
  TStrongObjectPtr<UObject> StrongExternHandler(ExternHandler);
  TStrongObjectPtr<UObject> StrongStoreDelegate(StoreDelegate);
  Submit(
    TEXT("nuxUpdateHandlers"),
    Args,
    [WeakSelf, WeakLife, SessionId, CppSendHandlers, CppSourceHandlers, NextHasSendKeys, NextUseDefaultAppAdapter, NextStoreMode, StrongExternHandler, StrongStoreDelegate](
      TSharedPtr<FJsonObject>,
      FNuxieError Error)
    {
      auto Active = WeakLife.Pin();
      if (!Active || !*Active || !WeakSelf.IsValid()) return;
      if (Error.Code != ENuxieErrorCode::None)
      {
        WeakSelf->NotifyControlError(SessionId, Error);
        return;
      }
      FSessionState* LiveState = WeakSelf->Sessions.Find(SessionId);
      if (!LiveState) return;
      LiveState->CppSendHandlers = CppSendHandlers;
      LiveState->CppSourceHandlers = CppSourceHandlers;
      LiveState->bHasSendKeys = NextHasSendKeys;
      LiveState->bUseDefaultAppAdapter = NextUseDefaultAppAdapter;
      LiveState->StoreMode = NextStoreMode;
      if (StrongExternHandler.IsValid())
      {
        WeakSelf->SessionExternHandlers.Add(SessionId, StrongExternHandler.Get());
      }
      if (StrongStoreDelegate.IsValid())
      {
        WeakSelf->SessionStoreDelegates.Add(SessionId, StrongStoreDelegate.Get());
      }
      else if (NextStoreMode != ENuxStoreMode::Custom)
      {
        WeakSelf->SessionStoreDelegates.Remove(SessionId);
      }
    });
}

void UNuxSubsystem::HandleEvent(const TSharedPtr<FJsonObject>& Envelope, const FString& RawEnvelopeJson)
{
  if (IsShuttingDown()) return;
  FString Name;
  const TSharedPtr<FJsonObject>* Payload = nullptr;
  if (!Envelope || !Envelope->TryGetStringField(TEXT("name"), Name) || !Envelope->TryGetObjectField(TEXT("payload"), Payload))
  {
    return;
  }
  if (Name == TEXT("nuxOutcome")) HandleOutcomeEvent(*Payload);
  else if (Name == TEXT("nuxExternCall")) HandleExternCallEvent(*Payload, RawEnvelopeJson);
  else if (Name == TEXT("nuxStoreRequest")) HandleStoreRequestEvent(*Payload, RawEnvelopeJson);
}

void UNuxSubsystem::HandleOutcomeEvent(const TSharedPtr<FJsonObject>& Payload)
{
  FString SessionId, Kind;
  if (!Payload->TryGetStringField(TEXT("sessionId"), SessionId) || !Payload->TryGetStringField(TEXT("kind"), Kind)) return;
  TObjectPtr<UNuxPresentationHandle> HandlePtr;
  if (!ActiveHandles.RemoveAndCopyValue(SessionId, HandlePtr)) return;
  FSessionState FinishedState;
  const bool bHadState = Sessions.RemoveAndCopyValue(SessionId, FinishedState);
  TObjectPtr<UObject> FinishedExternHandler;
  const bool bHadExternHandler = SessionExternHandlers.RemoveAndCopyValue(SessionId, FinishedExternHandler) && FinishedExternHandler != nullptr;
  const bool bHasDrainingHandlers =
    (bHadState && (FinishedState.bHasSendKeys || !FinishedState.CppSendHandlers.IsEmpty() || !FinishedState.CppSourceHandlers.IsEmpty()))
    || bHadExternHandler
    || OnExternCall.IsBound();
  if (bHasDrainingHandlers)
  {
    const double NowSeconds = FPlatformTime::Seconds();
    PruneDrainingSessions(NowSeconds);
    DrainingOrder.Remove(SessionId);
    DrainingSessions.Add(SessionId, bHadState ? MoveTemp(FinishedState) : FSessionState{});
    DrainingDeadlines.Add(SessionId, NowSeconds + DrainingSessionTtlSeconds);
    if (bHadExternHandler)
    {
      DrainingExternHandlers.Add(SessionId, FinishedExternHandler);
    }
    DrainingOrder.Add(SessionId);
    while (DrainingOrder.Num() > 32)
    {
      const FString Evicted = DrainingOrder[0];
      DrainingOrder.RemoveAt(0);
      DrainingDeadlines.Remove(Evicted);
      DrainingSessions.Remove(Evicted);
      DrainingExternHandlers.Remove(Evicted);
    }
    EnsureMaintenanceTicker();
  }
  SessionStoreDelegates.Remove(SessionId);
  InvalidateSessionPendingRequests(SessionId);
  if (!HandlePtr || HandlePtr->bHasOutcome) return;

  FNuxOutcome Outcome;
  if (Kind == TEXT("exited"))
  {
    Outcome = FNuxOutcome::Exited();
  }
  else if (Kind == TEXT("dismissed"))
  {
    FString Reason;
    Payload->TryGetStringField(TEXT("reason"), Reason);
    Outcome = FNuxOutcome::Dismissed(Reason);
  }
  else
  {
    FString Code, Message;
    Payload->TryGetStringField(TEXT("errorCode"), Code);
    Payload->TryGetStringField(TEXT("errorMessage"), Message);
    Outcome = FNuxOutcome::Failed(Code, Message);
  }
  HandlePtr->bHasOutcome = true;
  HandlePtr->Outcome = Outcome;
  HandlePtr->OnOutcome.Broadcast(Outcome);
}

void UNuxSubsystem::HandleExternCallEvent(const TSharedPtr<FJsonObject>& Payload, const FString& RawEnvelopeJson)
{
  FString RequestId, SessionId, Kind, Name, Library;
  if (!Payload->TryGetStringField(TEXT("requestId"), RequestId)
    || !Payload->TryGetStringField(TEXT("sessionId"), SessionId)
    || !Payload->TryGetStringField(TEXT("name"), Name))
  {
    return;
  }
  Payload->TryGetStringField(TEXT("kind"), Kind);
  Payload->TryGetStringField(TEXT("library"), Library);
  bool bAwaited = (Kind == TEXT("source"));
  Payload->TryGetBoolField(TEXT("awaited"), bAwaited);

  NuxJson::FValue RawRoot;
  FString ParseErr;
  const NuxJson::FValue* RawPayload = nullptr;
  if (NuxJson::Parse(RawEnvelopeJson, RawRoot, ParseErr))
  {
    RawPayload = NuxJson::FindFieldCaseSensitive(RawRoot, TEXT("payload"));
  }

  int64 ExpiresAtMs = 0;
  const bool bHasExpiresAt = TryReadExpiresAtMsFromRaw(RawPayload, Payload, ExpiresAtMs);
  if (bAwaited && bHasExpiresAt && CurrentUtcEpochMs() >= ExpiresAtMs)
  {
    return;
  }

  TMap<FString, FNuxValue> Arguments;
  bool bInvalidArguments = false;
  FString InvalidArgError;
  if (RawPayload)
  {
    if (const NuxJson::FValue* RawArgs = NuxJson::FindFieldCaseSensitive(*RawPayload, TEXT("arguments")))
    {
      if (RawArgs->Kind != NuxJson::EKind::Object)
      {
        bInvalidArguments = true;
        InvalidArgError = TEXT("Extern call arguments must be a JSON object.");
      }
      else
      {
        TMap<FString, FString> SeenCaseInsensitive;
        for (const auto& Pair : RawArgs->ObjectVal)
        {
          if (const FString* PreviousKey = SeenCaseInsensitive.Find(Pair.Key))
          {
            if (!PreviousKey->Equals(Pair.Key, ESearchCase::CaseSensitive))
            {
              bInvalidArguments = true;
              InvalidArgError = FString::Printf(
                TEXT("Case-colliding extern argument keys '%s' and '%s' cannot be represented in Unreal TMap<FString, FNuxValue>."),
                **PreviousKey,
                *Pair.Key);
              break;
            }
          }
          else
          {
            SeenCaseInsensitive.Add(Pair.Key, Pair.Key);
          }

          FString Canonical;
          FString NormErr;
          if (!NuxJson::NormalizeTaggedValue(Pair.Value, 0, Canonical, NormErr))
          {
            bInvalidArguments = true;
            InvalidArgError = NormErr;
            break;
          }
          FNuxValue Parsed;
          FString Ignored;
          if (!FNuxValue::TryParseTaggedJson(Canonical, Parsed, Ignored))
          {
            bInvalidArguments = true;
            InvalidArgError = Ignored;
            break;
          }
          Arguments.Add(Pair.Key, MoveTemp(Parsed));
        }
      }
    }
  }
  else
  {
    bInvalidArguments = true;
    InvalidArgError = ParseErr.IsEmpty() ? TEXT("Malformed extern call JSON envelope.") : ParseErr;
  }

  if (bInvalidArguments)
  {
    if (bAwaited)
    {
      auto Args = MakeShared<FJsonObject>();
      Args->SetStringField(TEXT("requestId"), RequestId);
      Args->SetStringField(TEXT("resultJson"), EncodeExternFailureJson(ENuxFailureCode::Shape, TEXT("invalid_arguments"), InvalidArgError));
      Submit(TEXT("completeNuxExternCall"), Args, {});
    }
    return;
  }

  UNuxExternRequest* Request = NewObject<UNuxExternRequest>(this);
  Request->Subsystem = this;
  Request->RequestId = RequestId;
  Request->SessionId = SessionId;
  Request->Call.Library = Library;
  Request->Call.Name = Name;
  Request->Call.bAwaited = bAwaited;
  Request->Call.Arguments = MoveTemp(Arguments);
  PendingRequests.Add(RequestId, Request);
  FPendingRequestMeta Meta;
  Meta.SessionId = SessionId;
  if (bAwaited && bHasExpiresAt)
  {
    Meta.ExpiresAtUtcMs = ExpiresAtMs;
  }
  else
  {
    Meta.FallbackDeadlineSeconds = FPlatformTime::Seconds() + 30.0;
  }
  PendingRequestMetas.Add(RequestId, MoveTemp(Meta));
  EnsureMaintenanceTicker();

  const bool bFireAndForgetSend = !bAwaited && Kind == TEXT("send");
  FSessionState* State = Sessions.Find(SessionId);
  bool bFromDraining = false;
  if (!State && bFireAndForgetSend)
  {
    PruneDrainingSessions(FPlatformTime::Seconds());
    State = DrainingSessions.Find(SessionId);
    bFromDraining = (State != nullptr);
  }
  if (!State)
  {
    Request->CompleteFailure(TEXT("session_closed"), TEXT("Standalone Nux session is no longer active."), ENuxFailureCode::Refused);
    return;
  }

  const FNuxExternKey Key(Name, Library);
  const FNuxExternCallback* Handler = nullptr;
  if (bAwaited || Kind == TEXT("source"))
  {
    Handler = State->CppSourceHandlers.Find(Key);
    if (!Handler) Handler = State->CppSendHandlers.Find(Key);
  }
  else
  {
    Handler = State->CppSendHandlers.Find(Key);
    if (!Handler) Handler = State->CppSourceHandlers.Find(Key);
  }
  if (Handler && *Handler)
  {
    (*Handler)(Request);
    return;
  }

  auto& ExternHandlerMap = bFromDraining ? DrainingExternHandlers : SessionExternHandlers;
  if (TObjectPtr<UObject>* HandlerObj = ExternHandlerMap.Find(SessionId);
    HandlerObj && *HandlerObj && (*HandlerObj)->GetClass()->ImplementsInterface(UNuxExternHandlerInterface::StaticClass()))
  {
    INuxExternHandlerInterface::Execute_HandleExternCall(HandlerObj->Get(), Request);
    return;
  }

  if (OnExternCall.IsBound())
  {
    OnExternCall.Broadcast(Request);
    return;
  }

  Request->CompleteFailure(TEXT("unhandled_extern"), TEXT("No Unreal handler registered for ") + Key.DisplayName(), ENuxFailureCode::Refused);
}

void UNuxSubsystem::HandleStoreRequestEvent(const TSharedPtr<FJsonObject>& Payload, const FString& RawEnvelopeJson)
{
  FString RequestId, SessionId, Operation, ProductId;
  if (!Payload->TryGetStringField(TEXT("requestId"), RequestId)
    || !Payload->TryGetStringField(TEXT("sessionId"), SessionId)
    || !Payload->TryGetStringField(TEXT("operation"), Operation))
  {
    return;
  }
  Payload->TryGetStringField(TEXT("productId"), ProductId);

  NuxJson::FValue RawRoot;
  FString ParseErr;
  const NuxJson::FValue* RawPayload = nullptr;
  if (NuxJson::Parse(RawEnvelopeJson, RawRoot, ParseErr))
  {
    RawPayload = NuxJson::FindFieldCaseSensitive(RawRoot, TEXT("payload"));
  }

  int64 ExpiresAtMs = 0;
  const bool bHasExpiresAt = TryReadExpiresAtMsFromRaw(RawPayload, Payload, ExpiresAtMs);
  if (bHasExpiresAt && CurrentUtcEpochMs() >= ExpiresAtMs)
  {
    return;
  }

  if (!Sessions.Contains(SessionId))
  {
    return;
  }

  UObject* Delegate = nullptr;
  if (TObjectPtr<UObject>* Found = SessionStoreDelegates.Find(SessionId))
  {
    if (*Found && (*Found)->GetClass()->ImplementsInterface(UNuxStoreDelegate::StaticClass()))
    {
      Delegate = Found->Get();
    }
  }

  auto MakeMeta = [&](double FallbackSeconds) {
    FPendingRequestMeta Meta;
    Meta.SessionId = SessionId;
    if (bHasExpiresAt)
    {
      Meta.ExpiresAtUtcMs = ExpiresAtMs;
    }
    else
    {
      Meta.FallbackDeadlineSeconds = FPlatformTime::Seconds() + FallbackSeconds;
    }
    return Meta;
  };

  if (Operation == TEXT("product"))
  {
    auto* Req = NewObject<UNuxStoreProductRequest>(this);
    Req->Subsystem = this;
    Req->RequestId = RequestId;
    Req->SessionId = SessionId;
    Req->ProductId = ProductId;
    PendingRequests.Add(RequestId, Req);
    PendingRequestMetas.Add(RequestId, MakeMeta(30.0));
    EnsureMaintenanceTicker();
    if (Delegate) INuxStoreDelegate::Execute_BeginFetchProduct(Delegate, Req);
    else Req->CompleteError(ENuxStoreErrorCode::Other, TEXT("No custom INuxStoreDelegate is registered."));
  }
  else if (Operation == TEXT("has"))
  {
    auto* Req = NewObject<UNuxStoreHasRequest>(this);
    Req->Subsystem = this;
    Req->RequestId = RequestId;
    Req->SessionId = SessionId;
    Req->ProductId = ProductId;
    PendingRequests.Add(RequestId, Req);
    PendingRequestMetas.Add(RequestId, MakeMeta(30.0));
    EnsureMaintenanceTicker();
    if (Delegate) INuxStoreDelegate::Execute_BeginCheckEntitlement(Delegate, Req);
    else Req->CompleteError(ENuxStoreErrorCode::Other, TEXT("No custom INuxStoreDelegate is registered."));
  }
  else if (Operation == TEXT("purchase") || Operation == TEXT("restore"))
  {
    auto* Req = NewObject<UNuxStoreStatusRequest>(this);
    Req->Subsystem = this;
    Req->RequestId = RequestId;
    Req->SessionId = SessionId;
    Req->ProductId = ProductId;
    Req->bIsRestore = (Operation == TEXT("restore"));
    PendingRequests.Add(RequestId, Req);
    PendingRequestMetas.Add(RequestId, MakeMeta(120.0));
    EnsureMaintenanceTicker();
    if (Delegate)
    {
      if (Req->bIsRestore) INuxStoreDelegate::Execute_BeginRestore(Delegate, Req);
      else INuxStoreDelegate::Execute_BeginPurchase(Delegate, Req);
    }
    else
    {
      Req->Complete(ENuxStorePurchaseStatus::Failed);
    }
  }
}

bool UNuxSubsystem::CompleteExternRequest(const FString& RequestId, const FNuxCallResult& Result)
{
  if (!ValidatePendingRequestForCompletion(RequestId)) return false;
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("requestId"), RequestId);
  Args->SetStringField(TEXT("resultJson"), EncodeExternResultJson(Result));
  if (!Submit(TEXT("completeNuxExternCall"), Args, {})) return false;
  PendingRequests.Remove(RequestId);
  PendingRequestMetas.Remove(RequestId);
  return true;
}

bool UNuxSubsystem::CompleteStoreProductFound(const FString& RequestId, const FNuxStoreProduct& Product)
{
  if (!ValidatePendingRequestForCompletion(RequestId)) return false;
  auto Resp = MakeShared<FJsonObject>();
  Resp->SetBoolField(TEXT("found"), true);
  Resp->SetObjectField(TEXT("product"), EncodeStoreProduct(Product));
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("requestId"), RequestId);
  Args->SetStringField(TEXT("responseJson"), NuxieWire::Json(Resp));
  if (!Submit(TEXT("completeNuxStoreProduct"), Args, {})) return false;
  PendingRequests.Remove(RequestId);
  PendingRequestMetas.Remove(RequestId);
  return true;
}

bool UNuxSubsystem::CompleteStoreProductNotFound(const FString& RequestId)
{
  if (!ValidatePendingRequestForCompletion(RequestId)) return false;
  auto Resp = MakeShared<FJsonObject>();
  Resp->SetBoolField(TEXT("found"), false);
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("requestId"), RequestId);
  Args->SetStringField(TEXT("responseJson"), NuxieWire::Json(Resp));
  if (!Submit(TEXT("completeNuxStoreProduct"), Args, {})) return false;
  PendingRequests.Remove(RequestId);
  PendingRequestMetas.Remove(RequestId);
  return true;
}

bool UNuxSubsystem::CompleteStoreProductError(const FString& RequestId, ENuxStoreErrorCode Code, const FString& Message)
{
  if (!ValidatePendingRequestForCompletion(RequestId)) return false;
  auto Resp = MakeShared<FJsonObject>();
  Resp->SetBoolField(TEXT("found"), false);
  Resp->SetStringField(TEXT("errorCode"), StoreErrorCodeWire(Code));
  Resp->SetStringField(TEXT("errorMessage"), Message);
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("requestId"), RequestId);
  Args->SetStringField(TEXT("responseJson"), NuxieWire::Json(Resp));
  if (!Submit(TEXT("completeNuxStoreProduct"), Args, {})) return false;
  PendingRequests.Remove(RequestId);
  PendingRequestMetas.Remove(RequestId);
  return true;
}

bool UNuxSubsystem::CompleteStoreHas(const FString& RequestId, bool bOwned)
{
  if (!ValidatePendingRequestForCompletion(RequestId)) return false;
  auto Resp = MakeShared<FJsonObject>();
  Resp->SetBoolField(TEXT("owned"), bOwned);
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("requestId"), RequestId);
  Args->SetStringField(TEXT("responseJson"), NuxieWire::Json(Resp));
  if (!Submit(TEXT("completeNuxStoreHas"), Args, {})) return false;
  PendingRequests.Remove(RequestId);
  PendingRequestMetas.Remove(RequestId);
  return true;
}

bool UNuxSubsystem::CompleteStoreHasError(const FString& RequestId, ENuxStoreErrorCode Code, const FString& Message)
{
  if (!ValidatePendingRequestForCompletion(RequestId)) return false;
  auto Resp = MakeShared<FJsonObject>();
  Resp->SetBoolField(TEXT("owned"), false);
  Resp->SetStringField(TEXT("errorCode"), StoreErrorCodeWire(Code));
  Resp->SetStringField(TEXT("errorMessage"), Message);
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("requestId"), RequestId);
  Args->SetStringField(TEXT("responseJson"), NuxieWire::Json(Resp));
  if (!Submit(TEXT("completeNuxStoreHas"), Args, {})) return false;
  PendingRequests.Remove(RequestId);
  PendingRequestMetas.Remove(RequestId);
  return true;
}

bool UNuxSubsystem::CompleteStoreStatus(const FString& RequestId, ENuxStorePurchaseStatus Status)
{
  if (!ValidatePendingRequestForCompletion(RequestId)) return false;
  auto Args = MakeShared<FJsonObject>();
  Args->SetStringField(TEXT("requestId"), RequestId);
  Args->SetStringField(TEXT("status"), StoreStatusWire(Status));
  if (!Submit(TEXT("completeNuxStoreStatus"), Args, {})) return false;
  PendingRequests.Remove(RequestId);
  PendingRequestMetas.Remove(RequestId);
  return true;
}

FNuxieDiagnostics UNuxSubsystem::Diagnose() const
{
  FNuxieDiagnostics Report;
  if (const UGameInstance* GameInstance = GetGameInstance())
  {
    if (const UNuxieSubsystem* Cloud = GameInstance->GetSubsystem<UNuxieSubsystem>())
    {
      Report = Cloud->Diagnose();
      Report.ActiveStandaloneSessions = ActiveHandles.Num();
      return Report;
    }
  }
  Report.WrapperVersion = TEXT("0.12.0");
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
  Report.bHasActiveNativeOwner = FNuxieSession::HasNativeOwner();
  Report.bHasActiveTransportConsumers = FNuxieTransportRouter::HasActiveConsumers();
  Report.ActiveStandaloneSessions = ActiveHandles.Num();
  if (!Report.bNativeAvailable)
  {
    Report.Warnings.Add(TEXT("Native Nuxie bridge is unavailable on this platform (expected iOS or Android client)."));
  }
  else if (!Report.bBridgeCompatible)
  {
    Report.Warnings.Add(FString::Printf(
      TEXT("Native bridge contract mismatch: expected %d, found %d. Rebuild and stage matching native artifacts."),
      Report.ExpectedBridgeContractVersion,
      Report.BridgeContractVersion));
  }
  return Report;
}
