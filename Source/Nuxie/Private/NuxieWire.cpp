#include "NuxieWire.h"
#include "Core/RequestLedger.h"
#include "Serialization/JsonReader.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"
namespace NuxieWire {
FString JsonValue(const TSharedPtr<FJsonValue>& Value) {
  if (!Value) return FString();
  FString Json;
  TArray<TSharedPtr<FJsonValue>> Values = { Value };
  if (!FJsonSerializer::Serialize(Values, TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json))) return FString();
  return Json.Mid(1, Json.Len() - 2);
}
TSharedPtr<FJsonValue> Value(const FString& Text) {
  // Unreal deserializes containers only. A one-element array admits scalar roots too.
  TArray<TSharedPtr<FJsonValue>> Values;
  if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(TEXT("[") + Text + TEXT("]")), Values) || Values.Num() != 1) return nullptr;
  return Values[0];
}
FObject Object(const FString& Text) { FObject R; FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), R); return R; }
FString Json(const FObject& Value) { FString R; if (Value) FJsonSerializer::Serialize(Value.ToSharedRef(), TJsonWriterFactory<>::Create(&R)); return R; }
FNuxieError Error(ENuxieErrorCode Code, const FString& Message, const FString& NativeCode) {
  FNuxieError R; R.Code=Code; R.Message=Message; R.NativeCode=NativeCode; return R;
}
static bool Integer(const FObject& V,const TCHAR* Key,int64& Out,bool Positive=false) {
  double N; if(!V->TryGetNumberField(Key,N)||!FMath::IsFinite(N)||N!=FMath::FloorToDouble(N)||FMath::Abs(N)>9007199254740991.0||(Positive&&N<=0))return false;
  Out=static_cast<int64>(N); return true;
}
static bool NullableInteger(const FObject& V,const TCHAR* Key,bool& Present,int64& Out) {
  auto Found=V->Values.Find(Key); if(!Found) return false;
  Present=(*Found)->Type!=EJson::Null;
  if(!Present) { Out=0; return true; }
  return Integer(V,Key,Out);
}
static bool OptionalInteger(const FObject& V,const TCHAR* Key,bool& Present,int64& Out) {
  auto Found=V->Values.Find(Key);
  Present=Found && (*Found)->Type!=EJson::Null;
  if(!Present) { Out=0; return true; }
  return Integer(V,Key,Out);
}
static bool OptionalString(const FObject& Object, const TCHAR* Key, bool& Present, FString& String) {
  const auto* Value = Object->Values.Find(Key);
  Present = Value && (*Value)->Type != EJson::Null;
  if (!Present) { String.Reset(); return true; }
  return (*Value)->TryGetString(String);
}
FNuxieError NativeError(const FObject& Value) {
  FString Code,Message;
  if (!Value || !Value->TryGetStringField(TEXT("code"),Code) || !Value->TryGetStringField(TEXT("message"),Message)) return Error(ENuxieErrorCode::InvalidResponse,TEXT("Malformed native error"));
  ENuxieErrorCode Kind=ENuxieErrorCode::NativeError;
  if (Code==TEXT("invalidArgument")) Kind=ENuxieErrorCode::InvalidArgument;
  else if (Code==TEXT("incompatibleBridge")) Kind=ENuxieErrorCode::IncompatibleBridge;
  else if (Code==TEXT("alreadyConfigured")) Kind=ENuxieErrorCode::AlreadyConfigured;
  else if (Code==TEXT("engineAlreadyAttached")) Kind=ENuxieErrorCode::SessionInUse;
  else if (Code==TEXT("sessionExpired")) Kind=ENuxieErrorCode::SDKShutdown;
  FNuxieError Out = Error(Kind,Message,Code);
  Out.Details = Properties(Value);
  bool bWebFunnel = false;
  if (Value->TryGetBoolField(TEXT("isWebFunnelError"), bWebFunnel) && bWebFunnel) {
    Out.bIsWebFunnelError = true;
    int64 StatusVal = 0;
    if (OptionalInteger(Value, TEXT("statusCode"), Out.bHasStatusCode, StatusVal) && Out.bHasStatusCode) {
      if (StatusVal >= MIN_int32 && StatusVal <= MAX_int32) Out.StatusCode = static_cast<int32>(StatusVal);
      else Out.bHasStatusCode = false;
    }
    OptionalString(Value, TEXT("manageUrl"), Out.bHasManageUrl, Out.ManageUrl);
    OptionalInteger(Value, TEXT("retryAfterMs"), Out.bHasRetryAfterMs, Out.RetryAfterMs);
    Value->TryGetBoolField(TEXT("isRetryable"), Out.bIsRetryable);
  }
  return Out;
}
static bool NullableString(const FObject& V,const TCHAR* Key,bool& Present,FString& Out) {
  auto Found=V->Values.Find(Key); if(!Found) return false;
  Present=(*Found)->Type!=EJson::Null;
  if(!Present) { Out.Reset(); return true; }
  return (*Found)->TryGetString(Out);
}
bool Access(const FObject& V,FNuxieFeatureAccess& Out) {
  return V&&V->TryGetStringField(TEXT("featureId"),Out.FeatureId)&&!Out.FeatureId.IsEmpty()
    &&V->TryGetBoolField(TEXT("allowed"),Out.bAllowed)
    &&V->TryGetBoolField(TEXT("isMetered"),Out.bIsMetered)
    &&V->TryGetBoolField(TEXT("unlimited"),Out.bUnlimited)
    &&NullableInteger(V,TEXT("balance"),Out.bHasBalance,Out.Balance)
    &&NullableInteger(V,TEXT("endsAtMs"),Out.bHasEndsAt,Out.EndsAtMs)
    &&NullableInteger(V,TEXT("staleAtMs"),Out.bHasStaleAt,Out.StaleAtMs);
}
bool Identity(const FObject& V,FNuxieIdentity& Out) {
  return V&&V->TryGetStringField(TEXT("distinctId"),Out.CustomerId)&&!Out.CustomerId.IsEmpty()&&V->TryGetStringField(TEXT("anonymousId"),Out.AnonymousId)&&V->TryGetBoolField(TEXT("isIdentified"),Out.bIdentified);
}
bool SpendResult(const FObject& V,FNuxieSpendResult& Out) {
  return V&&V->TryGetStringField(TEXT("featureId"),Out.FeatureId)&&!Out.FeatureId.IsEmpty()
    &&V->TryGetStringField(TEXT("operation"),Out.Operation)&&!Out.Operation.IsEmpty()
    &&Integer(V,TEXT("amount"),Out.Amount,true)
    &&V->TryGetBoolField(TEXT("spent"),Out.bSpent)
    &&NullableString(V,TEXT("reason"),Out.bHasReason,Out.Reason)
    &&Integer(V,TEXT("balance"),Out.Balance)
    &&V->TryGetBoolField(TEXT("unlimited"),Out.bUnlimited);
}
bool FeatureCollection(const FObject& V,FNuxieFeatureCollection& Out) {
  const FObject* All=nullptr;
  if(!V||!V->TryGetObjectField(TEXT("all"),All))return false;
  Out.All.Empty();
  for(const auto& Pair:(*All)->Values) { FNuxieFeatureAccess A; const FObject* Obj=nullptr; if(!Pair.Value->TryGetObject(Obj)||!Access(*Obj,A))return false; Out.All.Add(FString(Pair.Key.ToView()),A); }
  return true;
}
bool Snapshot(const FObject& V,FNuxieFeatureSnapshot& Out) {
  FString State; const FObject* All=nullptr;
  if(!V||!V->TryGetStringField(TEXT("identityGeneration"),Out.IdentityGeneration)||!nuxie::counter(TCHAR_TO_UTF8(*Out.IdentityGeneration))||!V->TryGetStringField(TEXT("revision"),Out.Revision)||!nuxie::counter(TCHAR_TO_UTF8(*Out.Revision))||!V->TryGetStringField(TEXT("state"),State)||!V->TryGetObjectField(TEXT("all"),All))return false;
  if(State==TEXT("ready"))Out.Kind=ENuxieFeatureStateKind::Ready;
  else if(State==TEXT("unknown"))Out.Kind=ENuxieFeatureStateKind::Unknown;
  else if(State==TEXT("reconciling"))Out.Kind=ENuxieFeatureStateKind::Reconciling;
  else return false;
  Out.All.Empty();
  for(const auto& Pair:(*All)->Values) { FNuxieFeatureAccess A; const FObject* Obj=nullptr; if(!Pair.Value->TryGetObject(Obj)||!Access(*Obj,A))return false; Out.All.Add(FString(Pair.Key.ToView()),A); }
  return true;
}
FNuxieProperties Properties(const FObject& V) { FNuxieProperties P; FString E; FNuxieProperties::TryParse(V?Json(V):TEXT("{}"),P,E);return P; }
bool Scalars(const FObject& Value, TMap<FString, FNuxieScalar>& Out) {
  if (!Value) return false;
  TMap<FString, FNuxieScalar> Result;
  for (const auto& Pair : Value->Values) {
    const FObject* Object = nullptr; FString Kind; FNuxieScalar Scalar;
    if (!Pair.Value->TryGetObject(Object) || !(*Object)->TryGetStringField(TEXT("kind"), Kind)) return false;
    if (Kind == TEXT("string")) { Scalar.Kind = ENuxieScalarKind::String; if (!(*Object)->TryGetStringField(TEXT("value"), Scalar.String)) return false; }
    else if (Kind == TEXT("integer")) {
      Scalar.Kind = ENuxieScalarKind::Integer; FString Digits;
      if (!(*Object)->TryGetStringField(TEXT("value"), Digits)) return false;
      const bool Negative = Digits.StartsWith(TEXT("-"));
      auto Magnitude = nuxie::counter(TCHAR_TO_UTF8(*(Negative ? Digits.Mid(1) : Digits)));
      if (!Magnitude || *Magnitude > (Negative ? 9223372036854775808ULL : 9223372036854775807ULL)) return false;
      Scalar.Integer = Negative ? (*Magnitude == 9223372036854775808ULL ? MIN_int64 : -static_cast<int64>(*Magnitude)) : static_cast<int64>(*Magnitude);
    } else if (Kind == TEXT("number")) { Scalar.Kind = ENuxieScalarKind::Number; if (!(*Object)->TryGetNumberField(TEXT("value"), Scalar.Number) || !FMath::IsFinite(Scalar.Number)) return false; }
    else if (Kind == TEXT("boolean")) { Scalar.Kind = ENuxieScalarKind::Boolean; if (!(*Object)->TryGetBoolField(TEXT("value"), Scalar.Boolean)) return false; }
    else return false;
    Result.Add(FString(Pair.Key.ToView()), Scalar);
  }
  Out = MoveTemp(Result); return true;
}
bool EncodeScalars(const TMap<FString, FNuxieScalar>& In, FObject& Out) {
  auto Root = MakeShared<FJsonObject>();
  for (const auto& Pair : In) {
    auto Tagged = MakeShared<FJsonObject>();
    switch (Pair.Value.Kind) {
      case ENuxieScalarKind::String:
        Tagged->SetStringField(TEXT("kind"), TEXT("string"));
        Tagged->SetStringField(TEXT("value"), Pair.Value.String);
        break;
      case ENuxieScalarKind::Integer:
        Tagged->SetStringField(TEXT("kind"), TEXT("integer"));
        Tagged->SetStringField(TEXT("value"), FString::Printf(TEXT("%lld"), Pair.Value.Integer));
        break;
      case ENuxieScalarKind::Number:
        if (!FMath::IsFinite(Pair.Value.Number)) return false;
        Tagged->SetStringField(TEXT("kind"), TEXT("number"));
        Tagged->SetNumberField(TEXT("value"), Pair.Value.Number);
        break;
      case ENuxieScalarKind::Boolean:
        Tagged->SetStringField(TEXT("kind"), TEXT("boolean"));
        Tagged->SetBoolField(TEXT("value"), Pair.Value.Boolean);
        break;
      default:
        return false;
    }
    Root->SetObjectField(Pair.Key, Tagged);
  }
  Out = MoveTemp(Root);
  return true;
}
static bool ParseWebReturnMode(const FString& Raw, ENuxieWebReturnMode& Out) {
  if (Raw == TEXT("push")) { Out = ENuxieWebReturnMode::Push; return true; }
  if (Raw == TEXT("replace")) { Out = ENuxieWebReturnMode::Replace; return true; }
  if (Raw == TEXT("go")) { Out = ENuxieWebReturnMode::Go; return true; }
  return false;
}
static bool ParseWebSessionLifecycleStatus(const FString& Raw, ENuxieWebSessionLifecycleStatus& Out) {
  if (Raw == TEXT("prepared")) { Out = ENuxieWebSessionLifecycleStatus::Prepared; return true; }
  if (Raw == TEXT("opened")) { Out = ENuxieWebSessionLifecycleStatus::Opened; return true; }
  if (Raw == TEXT("completed")) { Out = ENuxieWebSessionLifecycleStatus::Completed; return true; }
  if (Raw == TEXT("cancelled")) { Out = ENuxieWebSessionLifecycleStatus::Cancelled; return true; }
  if (Raw == TEXT("expired")) { Out = ENuxieWebSessionLifecycleStatus::Expired; return true; }
  return false;
}
static bool OptionalStringMap(const FObject& V, const TCHAR* Key, bool& Present, TMap<FString, FString>& Out) {
  Out.Empty();
  const auto* Found = V->Values.Find(Key);
  Present = Found && (*Found)->Type != EJson::Null;
  if (!Present) return true;
  const FObject* Obj = nullptr;
  if (!(*Found)->TryGetObject(Obj) || !Obj) return false;
  for (const auto& Pair : (*Obj)->Values) {
    FString Val;
    if (!Pair.Value->TryGetString(Val)) return false;
    Out.Add(FString(Pair.Key.ToView()), Val);
  }
  return true;
}
static bool OptionalProperties(const FObject& V, const TCHAR* Key, bool& Present, FNuxieProperties& Out) {
  Out = FNuxieProperties();
  const auto* Found = V->Values.Find(Key);
  Present = Found && (*Found)->Type != EJson::Null;
  if (!Present) return true;
  const FObject* Obj = nullptr;
  if (!(*Found)->TryGetObject(Obj) || !Obj) return false;
  FString Err;
  return FNuxieProperties::TryParse(Json(*Obj), Out, Err);
}
static bool OptionalReturnMode(const FObject& V, const TCHAR* Key, bool& Present, ENuxieWebReturnMode& Out) {
  Out = ENuxieWebReturnMode::Push;
  FString Raw;
  if (!OptionalString(V, Key, Present, Raw)) return false;
  if (!Present) return true;
  return ParseWebReturnMode(Raw, Out);
}
bool WebClaimRedemption(const FObject& V, FNuxieWebClaimRedemptionResult& Out) {
  Out = FNuxieWebClaimRedemptionResult();
  if (!V || !V->TryGetStringField(TEXT("status"), Out.Status) || !V->TryGetStringField(TEXT("outcome"), Out.Outcome) || !V->TryGetStringField(TEXT("kind"), Out.Kind)) return false;
  Out.bIsWebSessionReturn = Out.Kind == TEXT("web_session_return");
  bool bExplicitWebSession = false;
  if (V->TryGetBoolField(TEXT("isWebSessionReturn"), bExplicitWebSession)) Out.bIsWebSessionReturn = bExplicitWebSession;
  if (!OptionalString(V, TEXT("personId"), Out.bHasPersonId, Out.PersonId)) return false;
  if (!OptionalString(V, TEXT("verifiedEmail"), Out.bHasVerifiedEmail, Out.VerifiedEmail)) return false;
  if (!OptionalString(V, TEXT("stripeCustomerId"), Out.bHasStripeCustomerId, Out.StripeCustomerId)) return false;
  Out.Entitlements.Empty();
  const FObject* EntObj = nullptr;
  if (V->TryGetObjectField(TEXT("entitlements"), EntObj) && EntObj) {
    for (const auto& Pair : (*EntObj)->Values) {
      bool bFlag = false;
      if (!Pair.Value->TryGetBool(bFlag)) return false;
      Out.Entitlements.Add(FString(Pair.Key.ToView()), bFlag);
    }
  }
  Out.Features.Empty();
  const FObject* FeatObj = nullptr;
  if (V->TryGetObjectField(TEXT("features"), FeatObj) && FeatObj) {
    for (const auto& Pair : (*FeatObj)->Values) {
      const FObject* Item = nullptr;
      if (!Pair.Value->TryGetObject(Item) || !Item) return false;
      FNuxieWebClaimFeatureAccess Access;
      if (!(*Item)->TryGetBoolField(TEXT("active"), Access.bActive)) return false;
      (*Item)->TryGetBoolField(TEXT("unlimited"), Access.bUnlimited);
      if ((*Item)->Values.Contains(TEXT("balance")) && !NullableInteger(*Item, TEXT("balance"), Access.bHasBalance, Access.Balance)) return false;
      if ((*Item)->Values.Contains(TEXT("endsAtMs")) && !NullableInteger(*Item, TEXT("endsAtMs"), Access.bHasEndsAt, Access.EndsAtMs)) return false;
      Out.Features.Add(FString(Pair.Key.ToView()), Access);
    }
  }
  bool bHasCustomerProps = false;
  if (!OptionalProperties(V, TEXT("customerProperties"), bHasCustomerProps, Out.CustomerProperties)) return false;
  const auto* RawCtx = V->Values.Find(TEXT("webContext"));
  Out.bHasWebContext = RawCtx && (*RawCtx)->Type != EJson::Null;
  Out.WebContext = FNuxieWebClaimContext();
  if (Out.bHasWebContext) {
    const FObject* Ctx = nullptr;
    if (!(*RawCtx)->TryGetObject(Ctx) || !Ctx) return false;
    if (!OptionalString(*Ctx, TEXT("experienceId"), Out.WebContext.bHasExperienceId, Out.WebContext.ExperienceId)) return false;
    if (!OptionalString(*Ctx, TEXT("productId"), Out.WebContext.bHasProductId, Out.WebContext.ProductId)) return false;
    if (!OptionalString(*Ctx, TEXT("returnScreen"), Out.WebContext.bHasReturnScreen, Out.WebContext.ReturnScreen)) return false;
    const FObject* Quiz = nullptr;
    if ((*Ctx)->TryGetObjectField(TEXT("quizAnswers"), Quiz) && Quiz && !Scalars(*Quiz, Out.WebContext.QuizAnswers)) return false;
    const FObject* Attr = nullptr;
    if ((*Ctx)->TryGetObjectField(TEXT("attribution"), Attr) && Attr) {
      for (const auto& Pair : (*Attr)->Values) {
        FString Val;
        if (!Pair.Value->TryGetString(Val)) return false;
        Out.WebContext.Attribution.Add(FString(Pair.Key.ToView()), Val);
      }
    }
    const FObject* Vals = nullptr;
    if ((*Ctx)->TryGetObjectField(TEXT("values"), Vals) && Vals && !Scalars(*Vals, Out.WebContext.Values)) return false;
  }
  if (!OptionalString(V, TEXT("authoredExperienceId"), Out.bHasAuthoredExperienceId, Out.AuthoredExperienceId)) return false;
  if (!OptionalString(V, TEXT("returnRoute"), Out.bHasReturnRoute, Out.ReturnRoute)) return false;
  if (!OptionalStringMap(V, TEXT("returnParams"), Out.bHasReturnParams, Out.ReturnParams)) return false;
  if (!OptionalReturnMode(V, TEXT("returnMode"), Out.bHasReturnMode, Out.ReturnMode)) return false;
  if (!OptionalProperties(V, TEXT("persistedState"), Out.bHasPersistedState, Out.PersistedState)) return false;
  if (!OptionalString(V, TEXT("sessionId"), Out.bHasSessionId, Out.SessionId)) return false;
  Out.bCancelled = false;
  if (const auto* CancelledVal = V->Values.Find(TEXT("cancelled")); CancelledVal && (*CancelledVal)->Type != EJson::Null) {
    if (!(*CancelledVal)->TryGetBool(Out.bCancelled)) return false;
  }
  return true;
}
bool WebSession(const FObject& V, FNuxieWebSession& Out) {
  Out = FNuxieWebSession();
  return V
    && V->TryGetStringField(TEXT("sessionId"), Out.SessionId) && !Out.SessionId.IsEmpty()
    && V->TryGetStringField(TEXT("sessionUrl"), Out.SessionUrl) && !Out.SessionUrl.IsEmpty()
    && Integer(V, TEXT("expiresAtMs"), Out.ExpiresAtMs) && Out.ExpiresAtMs >= 0
    && OptionalString(V, TEXT("precreatedStripeSessionId"), Out.bHasPrecreatedStripeSessionId, Out.PrecreatedStripeSessionId);
}
bool WebSessionStatus(const FObject& V, FNuxieWebSessionStatus& Out) {
  Out = FNuxieWebSessionStatus();
  FString StatusRaw;
  if (!V
    || !V->TryGetStringField(TEXT("sessionId"), Out.SessionId) || Out.SessionId.IsEmpty()
    || !V->TryGetStringField(TEXT("status"), StatusRaw) || !ParseWebSessionLifecycleStatus(StatusRaw, Out.Status)
    || !Integer(V, TEXT("expiresAtMs"), Out.ExpiresAtMs) || Out.ExpiresAtMs < 0) {
    return false;
  }
  if (!OptionalString(V, TEXT("authoredExperienceId"), Out.bHasAuthoredExperienceId, Out.AuthoredExperienceId)) return false;
  if (!OptionalString(V, TEXT("targetRoute"), Out.bHasTargetRoute, Out.TargetRoute)) return false;
  if (!OptionalString(V, TEXT("returnRoute"), Out.bHasReturnRoute, Out.ReturnRoute)) return false;
  if (!OptionalStringMap(V, TEXT("returnParams"), Out.bHasReturnParams, Out.ReturnParams)) return false;
  if (!OptionalReturnMode(V, TEXT("returnMode"), Out.bHasReturnMode, Out.ReturnMode)) return false;
  if (!OptionalProperties(V, TEXT("persistedState"), Out.bHasPersistedState, Out.PersistedState)) return false;
  if (!OptionalString(V, TEXT("claimToken"), Out.bHasClaimToken, Out.ClaimToken)) return false;
  Out.bHasCompletedAt = false;
  Out.CompletedAtMs = 0;
  if (V->Values.Contains(TEXT("completedAtMs"))) {
    if (!NullableInteger(V, TEXT("completedAtMs"), Out.bHasCompletedAt, Out.CompletedAtMs)) return false;
    if (Out.bHasCompletedAt && Out.CompletedAtMs < 0) return false;
  }
  return true;
}
bool Product(const FObject& V, FNuxieStoreProduct& P) {
  if (!V || !V->TryGetStringField(TEXT("platform"), P.Platform) || (P.Platform != TEXT("ios") && P.Platform != TEXT("android")) || !V->TryGetStringField(TEXT("productId"), P.ProductId) || P.ProductId.IsEmpty() || !V->TryGetStringField(TEXT("storeProductId"), P.StoreProductId) || P.StoreProductId.IsEmpty()) return false;
#define FIELD(Key, Field) if (!OptionalString(V, TEXT(Key), P.bHas##Field, P.Field)) return false
  FIELD("placementId", PlacementId); FIELD("displayName", DisplayName); FIELD("description", Description); FIELD("displayPrice", DisplayPrice); FIELD("productType", ProductType);
  FIELD("period", Period); FIELD("billingPlan", BillingPlan); FIELD("eligibilityJws", EligibilityJws); FIELD("basePlanId", BasePlanId); FIELD("purchaseOptionId", PurchaseOptionId); FIELD("offerId", OfferId);
#undef FIELD
  const auto* Period = V->Values.Find(TEXT("periodCount"));
  P.bHasPeriodCount = Period && (*Period)->Type != EJson::Null;
  if (P.bHasPeriodCount && !Integer(V, TEXT("periodCount"), P.PeriodCount, true)) return false;
  const auto* RawTerms = V->Values.Find(TEXT("introductoryTerms"));
  P.bHasIntroductoryTerms = RawTerms && (*RawTerms)->Type != EJson::Null;
  if (P.bHasIntroductoryTerms) {
    const FObject* T = nullptr; auto& Terms = P.IntroductoryTerms;
    if (!(*RawTerms)->TryGetObject(T) || !(*T)->TryGetStringField(TEXT("price"), Terms.DisplayPrice) || !(*T)->TryGetStringField(TEXT("period"), Terms.Period) || !Integer(*T, TEXT("periodCount"), Terms.PeriodCount, true) || !Integer(*T, TEXT("cycles"), Terms.Cycles, true) || !(*T)->TryGetStringField(TEXT("paymentMode"), Terms.PaymentMode) || !(*T)->TryGetStringField(TEXT("displayDuration"), Terms.DisplayDuration)) return false;
  }
  const auto* RawPhases = V->Values.Find(TEXT("pricingPhases"));
  P.bHasPricingPhases = RawPhases && (*RawPhases)->Type != EJson::Null;
  P.PricingPhases.Reset();
  if (P.bHasPricingPhases) {
    const TArray<TSharedPtr<FJsonValue>>* Phases = nullptr;
    if (!(*RawPhases)->TryGetArray(Phases)) return false;
    for (const auto& Value : *Phases) {
      const FObject* O = nullptr; FNuxiePricingPhase Phase;
      if (!Value->TryGetObject(O) || !(*O)->TryGetStringField(TEXT("displayPrice"), Phase.DisplayPrice) || !(*O)->TryGetStringField(TEXT("billingPeriod"), Phase.BillingPeriod) || !Integer(*O, TEXT("billingCycleCount"), Phase.BillingCycleCount) || !Integer(*O, TEXT("recurrenceMode"), Phase.RecurrenceMode)) return false;
      P.PricingPhases.Add(Phase);
    }
  }
  return true;
}
}

bool NuxieWire::EventMatchesIdentity(const FObject& Value, const FString& Session, const FString& Generation, bool bChangingIdentity) {
  FString EventSession, EventGeneration;
  return Value && !bChangingIdentity && !Session.IsEmpty() && !Generation.IsEmpty()
    && Value->TryGetStringField(TEXT("session"), EventSession) && EventSession == Session
    && Value->TryGetStringField(TEXT("identityGeneration"), EventGeneration) && EventGeneration == Generation;
}
