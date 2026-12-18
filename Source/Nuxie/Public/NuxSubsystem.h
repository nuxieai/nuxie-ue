#pragma once
#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Dom/JsonObject.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "NuxTypes.h"
#include "NuxSubsystem.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxExternCallEvent, UNuxExternRequest*, Request);

/**
 * Zero-cloud standalone Nux + Primer runtime subsystem.
 * Does not require UNuxieSubsystem::Configure, a Nuxie API key, or any Nuxie cloud session.
 */
UCLASS()
class NUXIE_API UNuxSubsystem : public UGameInstanceSubsystem
{
  GENERATED_BODY()
public:
  virtual void Initialize(FSubsystemCollectionBase& Collection) override;
  virtual void Deinitialize() override;

  void Preload(const FNuxSource& Source, FNuxieCompletion Completion);
  void Present(const FNuxSource& Source, const FNuxConfiguration& Configuration, FNuxPresentCompletion Completion);
  UFUNCTION(BlueprintPure, Category="Nux") FNuxieDiagnostics Diagnose() const;
  int32 GetActiveSessionCount() const { return ActiveHandles.Num(); }

  /** Fallback Blueprint event fired when a standalone extern call has no per-session handler. */
  UPROPERTY(BlueprintAssignable, Category="Nux") FNuxExternCallEvent OnExternCall;

private:
  friend class UNuxPresentationHandle;
  friend class UNuxExternRequest;
  friend class UNuxStoreProductRequest;
  friend class UNuxStoreHasRequest;
  friend class UNuxStoreStatusRequest;

  struct FSessionState
  {
    TMap<FNuxExternKey, FNuxExternCallback> CppSendHandlers;
    TMap<FNuxExternKey, FNuxExternCallback> CppSourceHandlers;
    bool bHasSendKeys = false;
    bool bUseDefaultAppAdapter = true;
    ENuxStoreMode StoreMode = ENuxStoreMode::NativeDefault;
  };

  using FReplyCallback = TFunction<void(TSharedPtr<FJsonObject>, FNuxieError)>;

  struct FPendingReply
  {
    FReplyCallback Callback;
    double DeadlineSeconds = 0.0;
  };

  struct FPendingRequestMeta
  {
    FString SessionId;
    int64 ExpiresAtUtcMs = 0;
    double FallbackDeadlineSeconds = 0.0;
  };

  TSharedPtr<bool> Lifetime = MakeShared<bool>(true);
  bool bDeinitializing = false;
  bool bAttached = false;
  FTSTicker::FDelegateHandle MaintenanceTicker;
  TMap<FString, FPendingReply> PendingReplies;
  TMap<FString, FPendingRequestMeta> PendingRequestMetas;
  TMap<FString, FSessionState> Sessions;
  TMap<FString, FSessionState> DrainingSessions;
  TMap<FString, double> DrainingDeadlines;
  TArray<FString> DrainingOrder;

  UPROPERTY() TMap<FString, TObjectPtr<UNuxPresentationHandle>> ActiveHandles;
  UPROPERTY() TMap<FString, TObjectPtr<UNuxPresentationHandle>> PendingPresentHandles;
  UPROPERTY() TMap<FString, TObjectPtr<UObject>> SessionExternHandlers;
  UPROPERTY() TMap<FString, TObjectPtr<UObject>> DrainingExternHandlers;
  UPROPERTY() TMap<FString, TObjectPtr<UObject>> SessionStoreDelegates;
  UPROPERTY() TMap<FString, TObjectPtr<UObject>> PendingRequests;

  bool IsShuttingDown() const;
  bool EnsureAttached(FNuxieError& OutError);
  void EnsureMaintenanceTicker();
  bool TickMaintenance(float DeltaTime);
  void PruneDrainingSessions(double NowSeconds);
  bool IsRequestPending(const FString& RequestId) const;
  bool ValidatePendingRequestForCompletion(const FString& RequestId);
  void InvalidatePendingRequest(const FString& RequestId);
  void InvalidateSessionPendingRequests(const FString& SessionId);
  void NotifyControlError(const FString& SessionId, const FNuxieError& Error);
  bool Submit(const FString& Method, TSharedPtr<FJsonObject> Arguments, FReplyCallback Reply, double TimeoutSeconds = 60.0);
  void HandleReply(const FString& RequestId, TSharedPtr<FJsonObject> Value, FNuxieError Error);
  void HandleEvent(const TSharedPtr<FJsonObject>& Envelope, const FString& RawEnvelopeJson);
  void HandleOutcomeEvent(const TSharedPtr<FJsonObject>& Payload);
  void HandleExternCallEvent(const TSharedPtr<FJsonObject>& Payload, const FString& RawEnvelopeJson);
  void HandleStoreRequestEvent(const TSharedPtr<FJsonObject>& Payload, const FString& RawEnvelopeJson);

  void UpdateSessionResources(const FString& SessionId, const TMap<FString, FNuxValue>& Resources);
  void SetSessionColorScheme(const FString& SessionId, ENuxColorSchemeMode ColorScheme);
  void DismissSession(const FString& SessionId, const FString& Reason);
  void UpdateSessionHandlers(
    const FString& SessionId,
    const TArray<FNuxExternKey>& SendKeys,
    const TArray<FNuxExternKey>& SourceKeys,
    const TMap<FNuxExternKey, FNuxExternCallback>& CppSendHandlers,
    const TMap<FNuxExternKey, FNuxExternCallback>& CppSourceHandlers,
    UObject* ExternHandler,
    TOptional<bool> bUseDefaultAppAdapter,
    TOptional<ENuxStoreMode> StoreMode,
    UObject* StoreDelegate);

  bool CompleteExternRequest(const FString& RequestId, const FNuxCallResult& Result);
  bool CompleteStoreProductFound(const FString& RequestId, const FNuxStoreProduct& Product);
  bool CompleteStoreProductNotFound(const FString& RequestId);
  bool CompleteStoreProductError(const FString& RequestId, ENuxStoreErrorCode Code, const FString& Message);
  bool CompleteStoreHas(const FString& RequestId, bool bOwned);
  bool CompleteStoreHasError(const FString& RequestId, ENuxStoreErrorCode Code, const FString& Message);
  bool CompleteStoreStatus(const FString& RequestId, ENuxStorePurchaseStatus Status);
};
