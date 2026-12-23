#pragma once
#include "CoreMinimal.h"
#include "NuxieTypes.generated.h"

UENUM(BlueprintType)
enum class ENuxieEnvironment : uint8 { Production, Development };

UENUM(BlueprintType)
enum class ENuxieLogLevel : uint8 { Warning, Debug, Info, Error, None, Verbose };

UENUM(BlueprintType)
enum class ENuxieBillingMode : uint8 { Native, External };

UENUM(BlueprintType)
enum class ENuxieWebReturnMode : uint8 { Push, Replace, Go };

UENUM(BlueprintType)
enum class ENuxieWebSessionLifecycleStatus : uint8 { Prepared, Opened, Completed, Cancelled, Expired };

UENUM(BlueprintType)
enum class ENuxieStatusKind : uint8 { Unconfigured, Configuring, Ready, ShuttingDown, Failed };

UENUM(BlueprintType)
enum class ENuxieFeatureStateKind : uint8 { Unknown, Reconciling, Ready };

UENUM(BlueprintType)
enum class ENuxieErrorCode : uint8 { None, UnsupportedPlatform, InvalidArgument, NotConfigured, AlreadyConfigured, LifecycleBusy, IdentityChanged, SessionInUse, SDKShutdown, OperationTimeout, InvalidResponse, IncompatibleBridge, NativeError, Overloaded };

UENUM(BlueprintType)
enum class ENuxiePurchaseOutcome : uint8 { Purchased, Cancelled, Pending, Failed };

UENUM(BlueprintType)
enum class ENuxieRestoreOutcome : uint8 { Restored, NoPurchases, Failed };

struct FNuxieJsonValue;

/** JSON is stored by value. Use NuxieValues builders or validated parsing. */
USTRUCT(BlueprintType)
struct NUXIE_API FNuxieProperties
{
  GENERATED_BODY()
  FString ToJson() const { return Json; }
  static bool TryParse(const FString& Input, FNuxieProperties& Output, FString& Error);
  bool WithString(const FString& Name, const FString& Value, FString& Error);
  bool WithBool(const FString& Name, bool Value, FString& Error);
  bool WithInteger(const FString& Name, int64 Value, FString& Error);
  bool WithNumber(const FString& Name, double Value, FString& Error);
  bool WithNull(const FString& Name, FString& Error);
  bool WithObject(const FString& Name, const FNuxieProperties& Value, FString& Error);
  bool WithArray(const FString& Name, const TArray<FNuxieJsonValue>& Value, FString& Error);

private:
  UPROPERTY() FString Json = TEXT("{}");
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieJsonValue
{
  GENERATED_BODY()
  FString ToJson() const { return Json; }
  static bool TryParse(const FString& Input, FNuxieJsonValue& Output, FString& Error);
private:
  UPROPERTY() FString Json = TEXT("null");
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieError
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") ENuxieErrorCode Code = ENuxieErrorCode::None;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Message;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString NativeCode;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FNuxieProperties Details;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bIsWebFunnelError = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasStatusCode = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") int32 StatusCode = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasManageUrl = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString ManageUrl;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasRetryAfterMs = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") int64 RetryAfterMs = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bIsRetryable = false;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieStatus
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") ENuxieStatusKind Kind = ENuxieStatusKind::Unconfigured;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FNuxieError Error;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieDiagnostics
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") FString WrapperVersion = TEXT("0.14.0");
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") FString NativeVersion;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") FString Platform;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") bool bNativeAvailable = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") int32 ExpectedBridgeContractVersion = 1;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") int32 BridgeContractVersion = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") bool bBridgeCompatible = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") ENuxieStatusKind Status = ENuxieStatusKind::Unconfigured;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") bool bConfigured = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") bool bIdentified = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") bool bExternalPurchaseControllerBound = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") bool bHasActiveNativeOwner = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") bool bHasActiveTransportConsumers = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") int32 ActiveStandaloneSessions = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|Diagnostics") TArray<FString> Warnings;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieOptions
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") FString IOSPublicKey;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") FString AndroidPublicKey;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") ENuxieEnvironment Environment = ENuxieEnvironment::Production;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") ENuxieLogLevel LogLevel = ENuxieLogLevel::Warning;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") bool bExperiencesEnabled = true;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") ENuxieBillingMode BillingMode = ENuxieBillingMode::Native;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") TObjectPtr<UObject> ExternalController = nullptr;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieIdentityOptions
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") FNuxieProperties Properties;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") FNuxieProperties PropertiesSetOnce;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieIdentity
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString CustomerId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString AnonymousId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bIdentified = false;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieFeatureAccess
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString FeatureId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bAllowed = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bIsMetered = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bUnlimited = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasBalance = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 Balance = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasEndsAt = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 EndsAtMs = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasStaleAt = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 StaleAtMs = 0;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieFeatureState
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") ENuxieFeatureStateKind Kind = ENuxieFeatureStateKind::Unknown;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString CustomerId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString IdentityGeneration = TEXT("0");
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Revision = TEXT("0");
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasAccess = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FNuxieFeatureAccess Access;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieFeatureSnapshot
{
  GENERATED_BODY()
  FNuxieFeatureState Select(const FString& FeatureId) const;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") ENuxieFeatureStateKind Kind = ENuxieFeatureStateKind::Unknown;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString CustomerId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString IdentityGeneration = TEXT("0");
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Revision = TEXT("0");
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") TMap<FString, FNuxieFeatureAccess> All;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieFeatureCollection
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") TMap<FString, FNuxieFeatureAccess> All;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieFeatureQuery
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") int64 RequiredBalance = 1;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") bool bRefresh = false;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieSpendCommand
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") FString Operation;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie") int64 Amount = 1;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieSpendResult
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString FeatureId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Operation;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 Amount = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bSpent = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasReason = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Reason;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 Balance = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bUnlimited = false;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieExperienceContext
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString ExperienceId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasExperienceVersion = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString ExperienceVersion;
};

UENUM(BlueprintType)
enum class ENuxieScalarKind : uint8 { String, Integer, Number, Boolean };
USTRUCT(BlueprintType)
struct NUXIE_API FNuxieScalar {
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") ENuxieScalarKind Kind = ENuxieScalarKind::String;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString String;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 Integer = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") double Number = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool Boolean = false;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieAppAction
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasPayload = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Name;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") TMap<FString, FNuxieScalar> Payload;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FNuxieExperienceContext Experience;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieWebClaimFeatureAccess
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bActive = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bUnlimited = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasBalance = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") int64 Balance = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasEndsAt = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") int64 EndsAtMs = 0;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieWebClaimContext
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasExperienceId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString ExperienceId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasProductId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString ProductId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasReturnScreen = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString ReturnScreen;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") TMap<FString, FNuxieScalar> QuizAnswers;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") TMap<FString, FString> Attribution;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") TMap<FString, FNuxieScalar> Values;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieWebClaimRedemptionResult
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString Status;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString Outcome;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString Kind;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bIsWebSessionReturn = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasPersonId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString PersonId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasVerifiedEmail = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString VerifiedEmail;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasStripeCustomerId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString StripeCustomerId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") TMap<FString, bool> Entitlements;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") TMap<FString, FNuxieWebClaimFeatureAccess> Features;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FNuxieProperties CustomerProperties;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasWebContext = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FNuxieWebClaimContext WebContext;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasAuthoredExperienceId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString AuthoredExperienceId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasReturnRoute = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString ReturnRoute;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasReturnParams = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") TMap<FString, FString> ReturnParams;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasReturnMode = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") ENuxieWebReturnMode ReturnMode = ENuxieWebReturnMode::Push;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasPersistedState = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FNuxieProperties PersistedState;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasSessionId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString SessionId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bCancelled = false;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieOptionalWebClaimRedemption
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasClaim = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FNuxieWebClaimRedemptionResult Claim;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieWebSessionRequest
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString AuthoredExperienceId;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString ExperienceId;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString ExperienceVersionId;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString TargetRoute;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") TMap<FString, FString> TargetParams;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString TargetQuery;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") bool bHasPersistedState = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FNuxieProperties PersistedState;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString ProductId;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString Locale;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString CustomerEmail;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieWebSession
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString SessionId;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString SessionUrl;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") int64 ExpiresAtMs = 0;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") bool bHasPrecreatedStripeSessionId = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nuxie|WebFunnel") FString PrecreatedStripeSessionId;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieWebSessionStatus
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString SessionId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") ENuxieWebSessionLifecycleStatus Status = ENuxieWebSessionLifecycleStatus::Prepared;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasAuthoredExperienceId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString AuthoredExperienceId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasTargetRoute = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString TargetRoute;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasReturnRoute = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString ReturnRoute;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasReturnParams = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") TMap<FString, FString> ReturnParams;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasReturnMode = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") ENuxieWebReturnMode ReturnMode = ENuxieWebReturnMode::Push;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasPersistedState = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FNuxieProperties PersistedState;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasClaimToken = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") FString ClaimToken;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") bool bHasCompletedAt = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") int64 CompletedAtMs = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie|WebFunnel") int64 ExpiresAtMs = 0;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxiePricingPhase
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString DisplayPrice;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString BillingPeriod;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 BillingCycleCount = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 RecurrenceMode = 0;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieIntroductoryTerms {
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString DisplayPrice;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Period;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 PeriodCount = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 Cycles = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString PaymentMode;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString DisplayDuration;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxieStoreProduct
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Platform;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString ProductId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString StoreProductId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasPlacementId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString PlacementId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasDisplayName = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString DisplayName;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasDescription = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Description;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasDisplayPrice = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString DisplayPrice;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasProductType = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString ProductType;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasPeriod = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString Period;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasPeriodCount = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") int64 PeriodCount = 0;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasBillingPlan = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString BillingPlan;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasEligibilityJws = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString EligibilityJws;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasIntroductoryTerms = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FNuxieIntroductoryTerms IntroductoryTerms;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasBasePlanId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString BasePlanId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasPurchaseOptionId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString PurchaseOptionId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasOfferId = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") FString OfferId;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") bool bHasPricingPhases = false;
  UPROPERTY(BlueprintReadOnly, Category="Nuxie") TArray<FNuxiePricingPhase> PricingPhases;
};

template<typename T> class TNuxieResult
{
public:
  static TNuxieResult Success(T InValue) { TNuxieResult R; R.Value = MoveTemp(InValue); return R; }
  static TNuxieResult Failure(FNuxieError InError) { TNuxieResult R; R.Error = MoveTemp(InError); return R; }
  bool IsSuccess() const { return Value.IsSet(); }
  const T& GetValue() const { check(IsSuccess()); return Value.GetValue(); }
  const FNuxieError& GetError() const { check(!IsSuccess()); return Error; }
private:
  TOptional<T> Value;
  FNuxieError Error;
};
struct FNuxieResult
{
  FNuxieError Error;
  bool IsSuccess() const { return Error.Code == ENuxieErrorCode::None; }
  const FNuxieError& GetError() const { return Error; }
};
using FNuxieCompletion = TDelegate<void(const FNuxieResult&)>;
using FNuxieIdentityCompletion = TDelegate<void(const TNuxieResult<FNuxieIdentity>&)>;
using FNuxieFeatureCompletion = TDelegate<void(const TNuxieResult<FNuxieFeatureAccess>&)>;
using FNuxieSpendCompletion = TDelegate<void(const TNuxieResult<FNuxieSpendResult>&)>;
using FNuxieRefreshFeaturesCompletion = TDelegate<void(const TNuxieResult<FNuxieFeatureCollection>&)>;
using FNuxieNavigateCompletion = TDelegate<void(const TNuxieResult<bool>&)>;
using FNuxieWebClaimCheckCompletion = TDelegate<void(const TNuxieResult<bool>&)>;
using FNuxieOptionalWebClaimCompletion = TDelegate<void(const TNuxieResult<FNuxieOptionalWebClaimRedemption>&)>;
using FNuxieWebClaimCompletion = TDelegate<void(const TNuxieResult<FNuxieWebClaimRedemptionResult>&)>;
using FNuxieWebSessionCompletion = TDelegate<void(const TNuxieResult<FNuxieWebSession>&)>;
using FNuxieWebSessionStatusCompletion = TDelegate<void(const TNuxieResult<FNuxieWebSessionStatus>&)>;
