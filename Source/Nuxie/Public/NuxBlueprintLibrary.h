#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "NuxTypes.h"
#include "NuxBlueprintLibrary.generated.h"

UCLASS()
class NUXIE_API UNuxBlueprintLibrary : public UBlueprintFunctionLibrary
{
  GENERATED_BODY()
public:
  UFUNCTION(BlueprintPure, Category="Nux|Source") static FNuxSource AppBundleSource(const FString& Name) { return FNuxSource::AppBundle(Name); }
  UFUNCTION(BlueprintPure, Category="Nux|Source") static FNuxSource DirectorySource(const FString& Path, const FNuxTrustPolicy& Trust) { return FNuxSource::Directory(Path, Trust); }
  UFUNCTION(BlueprintPure, Category="Nux|Source") static FNuxSource ArchiveSource(const FString& Path, const FNuxTrustPolicy& Trust) { return FNuxSource::Archive(Path, Trust); }
  UFUNCTION(BlueprintPure, Category="Nux|Source") static FNuxSource RemoteSource(const FString& Url, const FNuxTrustPolicy& Trust, ENuxCachePolicy CachePolicy = ENuxCachePolicy::CacheFirstThenRefresh) { return FNuxSource::Remote(Url, Trust, CachePolicy); }

  UFUNCTION(BlueprintPure, Category="Nux|Trust") static FNuxTrustPolicy AppBundleTrust() { return FNuxTrustPolicy::AppBundle(); }
  UFUNCTION(BlueprintPure, Category="Nux|Trust") static FNuxTrustPolicy DevelopmentTrust(bool bAllowLoopbackHttp = true) { return FNuxTrustPolicy::Development(bAllowLoopbackHttp); }
  UFUNCTION(BlueprintPure, Category="Nux|Trust") static FNuxTrustPolicy UnsignedRemoteUnsafeTrust() { return FNuxTrustPolicy::UnsignedRemoteUnsafe(); }
  UFUNCTION(BlueprintPure, Category="Nux|Trust") static FNuxTrustPolicy SignedTrust(const TArray<FNuxPublicKey>& PublicKeys, const FString& BundleId) { return FNuxTrustPolicy::Signed(PublicKeys, BundleId); }

  UFUNCTION(BlueprintPure, Category="Nux|Values") static FNuxValue NullValue() { return FNuxValue::Null(); }
  UFUNCTION(BlueprintPure, Category="Nux|Values") static FNuxValue BoolValue(bool Value) { return FNuxValue::Bool(Value); }
  UFUNCTION(BlueprintCallable, Category="Nux|Values") static bool NumberValue(double Value, FNuxValue& OutValue, FString& Error) { return FNuxValue::TryNumber(Value, OutValue, Error); }
  UFUNCTION(BlueprintPure, Category="Nux|Values") static FNuxValue StringValue(const FString& Value) { return FNuxValue::String(Value); }
  UFUNCTION(BlueprintPure, Category="Nux|Values") static FNuxValue DurationMillisecondsValue(int64 Milliseconds) { return FNuxValue::DurationMilliseconds(Milliseconds); }
  UFUNCTION(BlueprintPure, Category="Nux|Values") static FNuxValue MomentMillisecondsValue(int64 Milliseconds) { return FNuxValue::MomentMilliseconds(Milliseconds); }
  UFUNCTION(BlueprintCallable, Category="Nux|Values") static bool ListValue(const TArray<FNuxValue>& Items, FNuxValue& OutValue, FString& Error) { return FNuxValue::TryList(Items, OutValue, Error); }
  UFUNCTION(BlueprintCallable, Category="Nux|Values") static bool RecordValue(const TMap<FString, FNuxValue>& Fields, FNuxValue& OutValue, FString& Error) { return FNuxValue::TryRecord(Fields, OutValue, Error); }
  UFUNCTION(BlueprintCallable, Category="Nux|Values") static bool ParseTaggedValue(const FString& TaggedJson, FNuxValue& OutValue, FString& Error) { return FNuxValue::TryParseTaggedJson(TaggedJson, OutValue, Error); }
  UFUNCTION(BlueprintPure, Category="Nux|Values") static FString ValueToTaggedJson(const FNuxValue& Value) { return Value.ToTaggedJson(); }

  UFUNCTION(BlueprintPure, Category="Nux") static FNuxExternKey ExternKey(const FString& Name, const FString& Library = TEXT("")) { return FNuxExternKey(Name, Library); }
  UFUNCTION(BlueprintPure, Category="Nux") static FNuxCallResult OkResult() { return FNuxCallResult::Ok(); }
  UFUNCTION(BlueprintPure, Category="Nux") static FNuxCallResult ValueResult(const FNuxValue& Value) { return FNuxCallResult::OkWithValue(Value); }
  UFUNCTION(BlueprintPure, Category="Nux") static FNuxCallResult FieldsResult(const TArray<FNuxValue>& Values) { return FNuxCallResult::Fields(Values); }
  UFUNCTION(BlueprintPure, Category="Nux") static FNuxCallResult FailureResult(const FString& Reason, const FString& Message, ENuxFailureCode Code = ENuxFailureCode::Error) { return FNuxCallResult::Failure(Reason, Message, Code); }
};
