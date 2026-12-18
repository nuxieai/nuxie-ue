#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "NuxieSubsystem.h"
#include "NuxieAsyncActions.generated.h"
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FNuxieAsyncSuccess);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxieAsyncFailure, const FNuxieError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxieIdentitySuccess, const FNuxieIdentity&, Identity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxieFeatureSuccess, const FNuxieFeatureAccess&, Access);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxieSpendSuccess, const FNuxieSpendResult&, Result);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxieRefreshFeaturesSuccess, const FNuxieFeatureCollection&, Features);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxieNavigateSuccess, bool, bHandled);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNuxieWebClaimCheckOutcome, bool, bCanHandle, const FNuxieError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNuxieOptionalWebClaimOutcome, const FNuxieOptionalWebClaimRedemption&, Result, const FNuxieError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNuxieWebClaimOutcome, const FNuxieWebClaimRedemptionResult&, Result, const FNuxieError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNuxieWebSessionOutcome, const FNuxieWebSession&, Session, const FNuxieError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxieWebSessionActionOutcome, const FNuxieError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNuxieWebSessionStatusOutcome, const FNuxieWebSessionStatus&, Status, const FNuxieError&, Error);

UCLASS()
class NUXIE_API UNuxieConfigureAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieAsyncSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Configure (Nuxie)"))
  static UNuxieConfigureAsyncAction* Configure(UObject* WorldContextObject, const FNuxieOptions& Options);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FNuxieOptions Options;
};

UCLASS()
class NUXIE_API UNuxieShutdownAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieAsyncSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Shutdown (Nuxie)"))
  static UNuxieShutdownAsyncAction* Shutdown(UObject* WorldContextObject);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
};

UCLASS()
class NUXIE_API UNuxieIdentifyAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieAsyncSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Identify (Nuxie)"))
  static UNuxieIdentifyAsyncAction* Identify(UObject* WorldContextObject, const FString& CustomerId, const FNuxieIdentityOptions& Options);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString CustomerId;
  UPROPERTY() FNuxieIdentityOptions Options;
};

UCLASS()
class NUXIE_API UNuxieResetAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieAsyncSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Reset (Nuxie)"))
  static UNuxieResetAsyncAction* Reset(UObject* WorldContextObject);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
};

UCLASS()
class NUXIE_API UNuxieGetIdentityAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieIdentitySuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="GetIdentity (Nuxie)"))
  static UNuxieGetIdentityAsyncAction* GetIdentity(UObject* WorldContextObject);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
};

UCLASS()
class NUXIE_API UNuxieCheckFeatureAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieFeatureSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="CheckFeature (Nuxie)"))
  static UNuxieCheckFeatureAsyncAction* CheckFeature(UObject* WorldContextObject, const FString& FeatureId, const FNuxieFeatureQuery& Query);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString FeatureId;
  UPROPERTY() FNuxieFeatureQuery Query;
};

UCLASS()
class NUXIE_API UNuxieSpendFeatureAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieSpendSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="SpendFeature (Nuxie)"))
  static UNuxieSpendFeatureAsyncAction* SpendFeature(UObject* WorldContextObject, const FString& FeatureId, const FNuxieSpendCommand& Command);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString FeatureId;
  UPROPERTY() FNuxieSpendCommand Command;
};

UCLASS()
class NUXIE_API UNuxieRefreshFeaturesAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieRefreshFeaturesSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="RefreshFeatures (Nuxie)"))
  static UNuxieRefreshFeaturesAsyncAction* RefreshFeatures(UObject* WorldContextObject);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
};

UCLASS()
class NUXIE_API UNuxieTriggerAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieAsyncSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Trigger (Nuxie)"))
  static UNuxieTriggerAsyncAction* Trigger(UObject* WorldContextObject, const FString& EventName, const FNuxieProperties& Properties);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString EventName;
  UPROPERTY() FNuxieProperties Properties;
};

UCLASS()
class NUXIE_API UNuxieDismissAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieAsyncSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Dismiss (Nuxie)"))
  static UNuxieDismissAsyncAction* Dismiss(UObject* WorldContextObject);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
};

UCLASS()
class NUXIE_API UNuxieNavigateAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieNavigateSuccess Success;
  UPROPERTY(BlueprintAssignable) FNuxieAsyncFailure Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Navigate (Nuxie)"))
  static UNuxieNavigateAsyncAction* Navigate(UObject* WorldContextObject, const FString& Url);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString Url;
};

UCLASS()
class NUXIE_API UNuxieCanHandleWebClaimUrlAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebClaimCheckOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebClaimCheckOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="CanHandleWebClaimUrl (Nuxie)"))
  static UNuxieCanHandleWebClaimUrlAsyncAction* CanHandleWebClaimUrl(UObject* WorldContextObject, const FString& Url, const FString& ClaimQueryParameter = TEXT(""));
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString Url;
  UPROPERTY() FString ClaimQueryParameter;
};

UCLASS()
class NUXIE_API UNuxieHandleDeepLinkAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieOptionalWebClaimOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieOptionalWebClaimOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="HandleDeepLink (Nuxie)"))
  static UNuxieHandleDeepLinkAsyncAction* HandleDeepLink(UObject* WorldContextObject, const FString& Url, const FString& ClaimQueryParameter = TEXT(""));
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString Url;
  UPROPERTY() FString ClaimQueryParameter;
};

UCLASS()
class NUXIE_API UNuxieHandleIntentAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieOptionalWebClaimOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieOptionalWebClaimOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="HandleIntent (Nuxie)"))
  static UNuxieHandleIntentAsyncAction* HandleIntent(UObject* WorldContextObject, const FString& ClaimQueryParameter = TEXT(""));
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString ClaimQueryParameter;
};

UCLASS()
class NUXIE_API UNuxieRedeemWebClaimUrlAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebClaimOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebClaimOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="RedeemWebClaimUrl (Nuxie)"))
  static UNuxieRedeemWebClaimUrlAsyncAction* RedeemWebClaimUrl(UObject* WorldContextObject, const FString& Url, const FString& ClaimQueryParameter = TEXT(""));
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString Url;
  UPROPERTY() FString ClaimQueryParameter;
};

UCLASS()
class NUXIE_API UNuxieRedeemWebClaimTokenAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebClaimOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebClaimOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="RedeemWebClaimToken (Nuxie)"))
  static UNuxieRedeemWebClaimTokenAsyncAction* RedeemWebClaimToken(UObject* WorldContextObject, const FString& Token);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString Token;
};

UCLASS()
class NUXIE_API UNuxiePrepareWebSessionAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="PrepareWebSession (Nuxie)"))
  static UNuxiePrepareWebSessionAsyncAction* PrepareWebSession(UObject* WorldContextObject, const FNuxieWebSessionRequest& Request);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FNuxieWebSessionRequest Request;
};

UCLASS()
class NUXIE_API UNuxieOpenWebSessionAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="OpenWebSession (Nuxie)"))
  static UNuxieOpenWebSessionAsyncAction* OpenWebSession(UObject* WorldContextObject, const FNuxieWebSessionRequest& Request);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FNuxieWebSessionRequest Request;
};

UCLASS()
class NUXIE_API UNuxieOpenPreparedWebSessionAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionActionOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionActionOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="OpenPreparedWebSession (Nuxie)"))
  static UNuxieOpenPreparedWebSessionAsyncAction* OpenPreparedWebSession(UObject* WorldContextObject, const FNuxieWebSession& WebSession);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FNuxieWebSession WebSession;
};

UCLASS()
class NUXIE_API UNuxieGetWebSessionStatusAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionStatusOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionStatusOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="GetWebSessionStatus (Nuxie)"))
  static UNuxieGetWebSessionStatusAsyncAction* GetWebSessionStatus(UObject* WorldContextObject, const FString& SessionId);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
  UPROPERTY() FString SessionId;
};

UCLASS()
class NUXIE_API UNuxieReconcilePendingWebSessionAsyncAction : public UBlueprintAsyncActionBase {
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionActionOutcome Success;
  UPROPERTY(BlueprintAssignable) FNuxieWebSessionActionOutcome Failure;
  UFUNCTION(BlueprintCallable, Category="Nuxie|WebFunnel", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="ReconcilePendingWebSession (Nuxie)"))
  static UNuxieReconcilePendingWebSessionAsyncAction* ReconcilePendingWebSession(UObject* WorldContextObject);
  void Activate() override;
private:
  UPROPERTY() TObjectPtr<UObject> Context;
  bool bActivated = false;
};
