#pragma once
#include "NuxieTypes.h"
#include "Dom/JsonObject.h"
namespace NuxieWire {
using FObject = TSharedPtr<FJsonObject>;
FObject Object(const FString& Json);
TSharedPtr<FJsonValue> Value(const FString& Json);
FString JsonValue(const TSharedPtr<FJsonValue>& Value);
FString Json(const FObject& Value);
bool EventMatchesIdentity(const FObject& Value, const FString& Session, const FString& Generation, bool bChangingIdentity);
FNuxieError Error(ENuxieErrorCode Code, const FString& Message, const FString& NativeCode = FString());
FNuxieError NativeError(const FObject& Value);
bool Access(const FObject& Value, FNuxieFeatureAccess& Out);
bool Identity(const FObject& Value, FNuxieIdentity& Out);
bool SpendResult(const FObject& Value, FNuxieSpendResult& Out);
bool FeatureCollection(const FObject& Value, FNuxieFeatureCollection& Out);
bool Snapshot(const FObject& Value, FNuxieFeatureSnapshot& Out);
FNuxieProperties Properties(const FObject& Value);
bool Scalars(const FObject& Value, TMap<FString, FNuxieScalar>& Out);
bool EncodeScalars(const TMap<FString, FNuxieScalar>& In, FObject& Out);
bool WebClaimRedemption(const FObject& Value, FNuxieWebClaimRedemptionResult& Out);
bool WebSession(const FObject& Value, FNuxieWebSession& Out);
bool WebSessionStatus(const FObject& Value, FNuxieWebSessionStatus& Out);
bool Product(const FObject& Value, FNuxieStoreProduct& Out);
}
