#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "NuxSubsystem.h"
#include "NuxieAsyncActions.h"
#include "NuxAsyncActions.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxPreloadAsyncEvent, const FNuxieError&, Error);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(
  FNuxPresentAsyncEvent,
  UNuxPresentationHandle*, Handle,
  const FNuxOutcome&, Outcome,
  const FNuxieError&, Error);

UCLASS()
class NUXIE_API UNuxPreloadAsyncAction : public UBlueprintAsyncActionBase
{
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxPreloadAsyncEvent Success;
  UPROPERTY(BlueprintAssignable) FNuxPreloadAsyncEvent Failure;

  UFUNCTION(BlueprintCallable, Category="Nux", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Preload (Nux)"))
  static UNuxPreloadAsyncAction* Preload(UObject* WorldContextObject, const FNuxSource& Source);
  void Activate() override;

private:
  UPROPERTY() TObjectPtr<UObject> Context;
  UPROPERTY() FNuxSource Source;
  bool bActivated = false;
};

UCLASS()
class NUXIE_API UNuxPresentExperienceAsyncAction : public UBlueprintAsyncActionBase
{
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintAssignable) FNuxPresentAsyncEvent Presented;
  UPROPERTY(BlueprintAssignable) FNuxPresentAsyncEvent Outcome;
  UPROPERTY(BlueprintAssignable) FNuxPresentAsyncEvent Failure;

  UFUNCTION(BlueprintCallable, Category="Nux", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DisplayName="Present Experience (Nux)"))
  static UNuxPresentExperienceAsyncAction* PresentExperience(UObject* WorldContextObject, const FNuxSource& Source, const FNuxConfiguration& Configuration);
  void Activate() override;

private:
  UFUNCTION() void HandleOutcome(const FNuxOutcome& InOutcome);

  UPROPERTY() TObjectPtr<UObject> Context;
  UPROPERTY() FNuxSource Source;
  UPROPERTY() FNuxConfiguration Configuration;
  UPROPERTY() TObjectPtr<UNuxPresentationHandle> ActiveHandle;
  bool bActivated = false;
};
