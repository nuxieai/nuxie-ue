#pragma once
#include "CoreMinimal.h"
#include "NuxieTypes.h"
#include "NuxieWebClaimProbe.generated.h"

UCLASS(NotBlueprintable, Transient)
class UNuxieWebClaimProbe : public UObject
{
  GENERATED_BODY()
public:
  int32 RedeemedCount = 0;
  int32 FailedCount = 0;
  FNuxieWebClaimRedemptionResult LastClaim;
  FNuxieError LastError;

  UFUNCTION()
  void HandleRedeemed(const FNuxieWebClaimRedemptionResult& Result)
  {
    ++RedeemedCount;
    LastClaim = Result;
  }

  UFUNCTION()
  void HandleFailed(const FNuxieError& Error)
  {
    ++FailedCount;
    LastError = Error;
  }
};
