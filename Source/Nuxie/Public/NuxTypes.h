#pragma once
#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "NuxieTypes.h"
#include "NuxTypes.generated.h"

class UNuxSubsystem;

UENUM(BlueprintType)
enum class ENuxSourceKind : uint8
{
  AppBundle,
  Directory,
  Archive,
  Remote,
};

UENUM(BlueprintType)
enum class ENuxTrustPolicyKind : uint8
{
  AppBundle,
  Signed,
  Development,
  UnsignedRemoteUnsafe,
};

UENUM(BlueprintType)
enum class ENuxCachePolicy : uint8
{
  CacheFirstThenRefresh,
  NetworkFirstWithFallback,
  CacheOnly,
};

UENUM(BlueprintType)
enum class ENuxPresentationMode : uint8
{
  Automatic,
  InlineOnly,
  NativeModals,
};

UENUM(BlueprintType)
enum class ENuxColorSchemeMode : uint8
{
  System,
  Light,
  Dark,
};

UENUM(BlueprintType)
enum class ENuxStoreMode : uint8
{
  NativeDefault,
  Disabled,
  Custom,
};

UENUM(BlueprintType)
enum class ENuxStoreOfferKind : uint8
{
  FreeTrial,
  PayAsYouGo,
  PayUpFront,
};

UENUM(BlueprintType)
enum class ENuxStorePurchaseStatus : uint8
{
  Completed,
  Canceled,
  Failed,
  Pending,
};

UENUM(BlueprintType)
enum class ENuxStoreErrorCode : uint8
{
  Offline,
  Timeout,
  Other,
};

UENUM(BlueprintType)
enum class ENuxFailureCode : uint8
{
  Offline,
  Timeout,
  Refused,
  Shape,
  Error,
};

UENUM(BlueprintType)
enum class ENuxCallResultKind : uint8
{
  Ok,
  Fields,
  Failure,
};

UENUM(BlueprintType)
enum class ENuxOutcomeKind : uint8
{
  Exited,
  Dismissed,
  Failed,
};

UENUM(BlueprintType)
enum class ENuxValueKind : uint8
{
  Null,
  Bool,
  Number,
  String,
  DurationMilliseconds,
  MomentMilliseconds,
  List,
  Record,
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxPublicKey
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") FString Key;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") FString Id;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxTrustPolicy
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") ENuxTrustPolicyKind Kind = ENuxTrustPolicyKind::AppBundle;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") TArray<FNuxPublicKey> PublicKeys;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") FString BundleId;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") bool bHasMinimumVersion = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") int64 MinimumVersion = 1;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") bool bEnforceExpiration = true;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") int64 ClockSkewToleranceMs = 300000;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") bool bEnforceMonotonicVersion = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") FString WatermarkStoragePath;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") FString AntiRollbackTrustDomain;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Trust") bool bAllowLoopbackHttp = true;

  static FNuxTrustPolicy AppBundle();
  static FNuxTrustPolicy Development(bool bInAllowLoopbackHttp = true);
  static FNuxTrustPolicy UnsignedRemoteUnsafe();
  static FNuxTrustPolicy Signed(const TArray<FNuxPublicKey>& InPublicKeys, const FString& InBundleId);
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxSource
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") ENuxSourceKind Kind = ENuxSourceKind::AppBundle;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FString Location;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FNuxTrustPolicy Trust;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") ENuxCachePolicy CachePolicy = ENuxCachePolicy::CacheFirstThenRefresh;

  static FNuxSource AppBundle(const FString& Name);
  static FNuxSource Directory(const FString& Path, const FNuxTrustPolicy& InTrust = FNuxTrustPolicy::Development());
  static FNuxSource Archive(const FString& Path, const FNuxTrustPolicy& InTrust);
  static FNuxSource Remote(const FString& Url, const FNuxTrustPolicy& InTrust, ENuxCachePolicy InCachePolicy = ENuxCachePolicy::CacheFirstThenRefresh);
};

/** Recursive lossless Primer value stored as canonical tagged JSON. */
USTRUCT(BlueprintType)
struct NUXIE_API FNuxValue
{
  GENERATED_BODY()
  static FNuxValue Null();
  static FNuxValue Bool(bool Value);
  static bool TryNumber(double Value, FNuxValue& OutValue, FString& Error);
  static FNuxValue String(const FString& Value);
  static FNuxValue DurationMilliseconds(int64 Milliseconds);
  static FNuxValue MomentMilliseconds(int64 Milliseconds);
  static bool TryList(const TArray<FNuxValue>& Items, FNuxValue& OutValue, FString& Error);
  static bool TryRecord(const TMap<FString, FNuxValue>& Fields, FNuxValue& OutValue, FString& Error);
  static bool TryParseTaggedJson(const FString& InTaggedJson, FNuxValue& OutValue, FString& Error);

  ENuxValueKind GetKind() const;
  FString ToTaggedJson() const { return TaggedJson; }
  bool operator==(const FNuxValue& Other) const { return TaggedJson.Equals(Other.TaggedJson, ESearchCase::CaseSensitive); }
  bool operator!=(const FNuxValue& Other) const { return !(*this == Other); }

private:
  UPROPERTY() FString TaggedJson = TEXT("{\"t\":\"null\"}");
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxExternKey
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FString Library;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FString Name;

  FNuxExternKey() = default;
  explicit FNuxExternKey(const FString& InName, const FString& InLibrary = FString())
    : Library(InLibrary.TrimStartAndEnd()), Name(InName.TrimStartAndEnd()) {}

  FString DisplayName() const { return Library.IsEmpty() ? Name : Library + TEXT("::") + Name; }
  bool operator==(const FNuxExternKey& Other) const
  {
    return Library.Equals(Other.Library, ESearchCase::CaseSensitive)
      && Name.Equals(Other.Name, ESearchCase::CaseSensitive);
  }
  bool operator!=(const FNuxExternKey& Other) const { return !(*this == Other); }
};

FORCEINLINE uint32 GetTypeHash(const FNuxExternKey& Key)
{
  return HashCombine(FCrc::StrCrc32(*Key.Library), FCrc::StrCrc32(*Key.Name));
}

USTRUCT(BlueprintType)
struct NUXIE_API FNuxExternCall
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nux") FString Library;
  UPROPERTY(BlueprintReadOnly, Category="Nux") FString Name;
  UPROPERTY(BlueprintReadOnly, Category="Nux") bool bAwaited = false;
  UPROPERTY(BlueprintReadOnly, Category="Nux") TMap<FString, FNuxValue> Arguments;

  FNuxExternKey Key() const { return FNuxExternKey(Name, Library); }
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxCallResult
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") ENuxCallResultKind Kind = ENuxCallResultKind::Ok;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") bool bHasValue = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FNuxValue Value;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") TArray<FNuxValue> FieldValues;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") ENuxFailureCode FailureCode = ENuxFailureCode::Error;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FString Reason;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FString Message;

  static FNuxCallResult Ok();
  static FNuxCallResult OkWithValue(const FNuxValue& InValue);
  static FNuxCallResult Fields(const TArray<FNuxValue>& InValues);
  static FNuxCallResult Failure(const FString& InReason, const FString& InMessage, ENuxFailureCode InCode = ENuxFailureCode::Error);
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxStoreOffer
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") ENuxStoreOfferKind Kind = ENuxStoreOfferKind::FreeTrial;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FString Price;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FString Period;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") bool bHasUnits = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") double Units = 0.0;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") bool bHasPeriods = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") double Periods = 0.0;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") bool bEligible = true;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxStoreProduct
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FString Id;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FString Title;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FString Price;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FString Period;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FString PerMonth;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") bool bOwned = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") bool bHasOffer = false;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux|Store") FNuxStoreOffer Offer;
};

USTRUCT(BlueprintType)
struct NUXIE_API FNuxOutcome
{
  GENERATED_BODY()
  UPROPERTY(BlueprintReadOnly, Category="Nux") ENuxOutcomeKind Kind = ENuxOutcomeKind::Exited;
  UPROPERTY(BlueprintReadOnly, Category="Nux") FString Reason;
  UPROPERTY(BlueprintReadOnly, Category="Nux") FString ErrorCode;
  UPROPERTY(BlueprintReadOnly, Category="Nux") FString ErrorMessage;

  static FNuxOutcome Exited();
  static FNuxOutcome Dismissed(const FString& InReason = FString());
  static FNuxOutcome Failed(const FString& InCode, const FString& InMessage);
};

UCLASS(BlueprintType)
class NUXIE_API UNuxExternRequest : public UObject
{
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintReadOnly, Category="Nux") FString SessionId;
  UPROPERTY(BlueprintReadOnly, Category="Nux") FNuxExternCall Call;

  UFUNCTION(BlueprintCallable, Category="Nux") bool Complete(const FNuxCallResult& Result);
  UFUNCTION(BlueprintCallable, Category="Nux") bool CompleteOk() { return Complete(FNuxCallResult::Ok()); }
  UFUNCTION(BlueprintCallable, Category="Nux") bool CompleteValue(const FNuxValue& Value) { return Complete(FNuxCallResult::OkWithValue(Value)); }
  UFUNCTION(BlueprintCallable, Category="Nux") bool CompleteFields(const TArray<FNuxValue>& Values) { return Complete(FNuxCallResult::Fields(Values)); }
  UFUNCTION(BlueprintCallable, Category="Nux") bool CompleteFailure(const FString& Reason, const FString& Message, ENuxFailureCode Code = ENuxFailureCode::Error)
  {
    return Complete(FNuxCallResult::Failure(Reason, Message, Code));
  }
  UFUNCTION(BlueprintPure, Category="Nux") bool IsPending() const;

private:
  friend class UNuxSubsystem;
  TWeakObjectPtr<UNuxSubsystem> Subsystem;
  FString RequestId;
  bool bPending = true;
};

UCLASS(BlueprintType)
class NUXIE_API UNuxStoreProductRequest : public UObject
{
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintReadOnly, Category="Nux|Store") FString SessionId;
  UPROPERTY(BlueprintReadOnly, Category="Nux|Store") FString ProductId;

  UFUNCTION(BlueprintCallable, Category="Nux|Store") bool CompleteFound(const FNuxStoreProduct& Product);
  UFUNCTION(BlueprintCallable, Category="Nux|Store") bool CompleteNotFound();
  UFUNCTION(BlueprintCallable, Category="Nux|Store") bool CompleteError(ENuxStoreErrorCode Code, const FString& Message);
  UFUNCTION(BlueprintPure, Category="Nux|Store") bool IsPending() const;

private:
  friend class UNuxSubsystem;
  TWeakObjectPtr<UNuxSubsystem> Subsystem;
  FString RequestId;
  bool bPending = true;
};

UCLASS(BlueprintType)
class NUXIE_API UNuxStoreHasRequest : public UObject
{
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintReadOnly, Category="Nux|Store") FString SessionId;
  UPROPERTY(BlueprintReadOnly, Category="Nux|Store") FString ProductId;

  UFUNCTION(BlueprintCallable, Category="Nux|Store") bool Complete(bool bOwned);
  UFUNCTION(BlueprintCallable, Category="Nux|Store") bool CompleteError(ENuxStoreErrorCode Code, const FString& Message);
  UFUNCTION(BlueprintPure, Category="Nux|Store") bool IsPending() const;

private:
  friend class UNuxSubsystem;
  TWeakObjectPtr<UNuxSubsystem> Subsystem;
  FString RequestId;
  bool bPending = true;
};

UCLASS(BlueprintType)
class NUXIE_API UNuxStoreStatusRequest : public UObject
{
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintReadOnly, Category="Nux|Store") FString SessionId;
  UPROPERTY(BlueprintReadOnly, Category="Nux|Store") FString ProductId;
  UPROPERTY(BlueprintReadOnly, Category="Nux|Store") bool bIsRestore = false;

  UFUNCTION(BlueprintCallable, Category="Nux|Store") bool Complete(ENuxStorePurchaseStatus Status);
  UFUNCTION(BlueprintPure, Category="Nux|Store") bool IsPending() const;

private:
  friend class UNuxSubsystem;
  TWeakObjectPtr<UNuxSubsystem> Subsystem;
  FString RequestId;
  bool bPending = true;
};

UINTERFACE(BlueprintType)
class NUXIE_API UNuxStoreDelegate : public UInterface { GENERATED_BODY() };

class NUXIE_API INuxStoreDelegate
{
  GENERATED_BODY()
public:
  UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Nux|Store") void BeginFetchProduct(UNuxStoreProductRequest* Request);
  virtual void BeginFetchProduct_Implementation(UNuxStoreProductRequest* Request);
  UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Nux|Store") void BeginCheckEntitlement(UNuxStoreHasRequest* Request);
  virtual void BeginCheckEntitlement_Implementation(UNuxStoreHasRequest* Request);
  UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Nux|Store") void BeginPurchase(UNuxStoreStatusRequest* Request);
  virtual void BeginPurchase_Implementation(UNuxStoreStatusRequest* Request);
  UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Nux|Store") void BeginRestore(UNuxStoreStatusRequest* Request);
  virtual void BeginRestore_Implementation(UNuxStoreStatusRequest* Request);
};

UINTERFACE(BlueprintType)
class NUXIE_API UNuxExternHandlerInterface : public UInterface { GENERATED_BODY() };

class NUXIE_API INuxExternHandlerInterface
{
  GENERATED_BODY()
public:
  UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Nux") void HandleExternCall(UNuxExternRequest* Request);
  virtual void HandleExternCall_Implementation(UNuxExternRequest* Request);
};

using FNuxExternCallback = TFunction<void(UNuxExternRequest*)>;

USTRUCT(BlueprintType)
struct NUXIE_API FNuxConfiguration
{
  GENERATED_BODY()
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") TMap<FString, FNuxValue> Resources;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FString StartEvent;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") TMap<FString, FNuxValue> StartArguments;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") ENuxPresentationMode PresentationMode = ENuxPresentationMode::Automatic;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") ENuxColorSchemeMode ColorScheme = ENuxColorSchemeMode::System;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") FString PersistencePath;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") bool bUseDefaultAppAdapter = true;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") ENuxStoreMode StoreMode = ENuxStoreMode::NativeDefault;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") TObjectPtr<UObject> StoreDelegate = nullptr;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") TArray<FNuxExternKey> SendKeys;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") TArray<FNuxExternKey> SourceKeys;
  UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Nux") TObjectPtr<UObject> ExternHandler = nullptr;

  /** Optional C++ per-key handlers; their keys are automatically registered alongside SendKeys/SourceKeys. */
  TMap<FNuxExternKey, FNuxExternCallback> CppSendHandlers;
  TMap<FNuxExternKey, FNuxExternCallback> CppSourceHandlers;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxOutcomeEvent, const FNuxOutcome&, Outcome);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNuxControlErrorEvent, const FNuxieError&, Error);

UCLASS(BlueprintType)
class NUXIE_API UNuxPresentationHandle : public UObject
{
  GENERATED_BODY()
public:
  UPROPERTY(BlueprintReadOnly, Category="Nux") FString SessionId;
  UPROPERTY(BlueprintReadOnly, Category="Nux") bool bHasOutcome = false;
  UPROPERTY(BlueprintReadOnly, Category="Nux") FNuxOutcome Outcome;
  UPROPERTY(BlueprintAssignable, Category="Nux") FNuxOutcomeEvent OnOutcome;
  UPROPERTY(BlueprintAssignable, Category="Nux") FNuxControlErrorEvent OnControlError;

  UFUNCTION(BlueprintCallable, Category="Nux") void UpdateResources(const TMap<FString, FNuxValue>& Resources);
  UFUNCTION(BlueprintCallable, Category="Nux") void SetResource(const FString& Name, const FNuxValue& Value);
  UFUNCTION(BlueprintCallable, Category="Nux") void SetColorScheme(ENuxColorSchemeMode ColorScheme);
  UFUNCTION(BlueprintCallable, Category="Nux") void Dismiss(const FString& Reason = TEXT(""));
  void UpdateHandlers(
    const TArray<FNuxExternKey>& SendKeys,
    const TArray<FNuxExternKey>& SourceKeys,
    const TMap<FNuxExternKey, FNuxExternCallback>& CppSendHandlers = {},
    const TMap<FNuxExternKey, FNuxExternCallback>& CppSourceHandlers = {},
    UObject* ExternHandler = nullptr,
    TOptional<bool> bUseDefaultAppAdapter = {},
    TOptional<ENuxStoreMode> StoreMode = {},
    UObject* StoreDelegate = nullptr);

private:
  friend class UNuxSubsystem;
  TWeakObjectPtr<UNuxSubsystem> Subsystem;
};

using FNuxPresentCompletion = TDelegate<void(const TNuxieResult<UNuxPresentationHandle*>&)>;
