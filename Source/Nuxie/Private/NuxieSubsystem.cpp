#include "NuxieSubsystem.h"
#include "NuxieSession.h"
#include "NuxiePurchaseController.h"
namespace {
auto Args() { return MakeShared<FJsonObject>(); }
FNuxieError Invalid(const FString& Message) { return NuxieWire::Error(ENuxieErrorCode::InvalidArgument, Message); }
FNuxieError NotConfigured() { return NuxieWire::Error(ENuxieErrorCode::NotConfigured, TEXT("Configure Nuxie first.")); }
void Fail(FNuxieCompletion Completion, FNuxieError Error) { FNuxieSession::Defer([Completion, Error]() { FNuxieResult Result; Result.Error = Error; Completion.ExecuteIfBound(Result); }); }
FNuxieSession::FReply VoidReply(FNuxieCompletion Completion) { return [Completion](NuxieWire::FObject, FNuxieError Error) { FNuxieResult Result; Result.Error = Error; Completion.ExecuteIfBound(Result); }; }
bool Nonempty(const FString& Value) { return !Value.TrimStartAndEnd().IsEmpty(); }
}
void UNuxieSubsystem::Initialize(FSubsystemCollectionBase& Collection) { Super::Initialize(Collection); CompletionLifetime = MakeShared<bool>(true); }
void UNuxieSubsystem::Deinitialize() {
  *CompletionLifetime = false;
  OnDeinitializing.Broadcast();
  OnDeinitializing.Clear();
  InvalidateCheckout();
  if (Session) Session->DetachOwner();
  PurchaseController = nullptr;
  Session.Reset();
  Super::Deinitialize();
}
void UNuxieSubsystem::Configure(const FNuxieOptions& Options, FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); FNuxieSession::Configure(this, Options, MoveTemp(Completion)); }
void UNuxieSubsystem::Shutdown(FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); FNuxieSession::ShutdownFor(this, MoveTemp(Completion)); }
void UNuxieSubsystem::Identify(const FString& CustomerId, const FNuxieIdentityOptions& Options, FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Nonempty(CustomerId)) { Fail(Completion, Invalid(TEXT("Customer ID must not be empty."))); return; }
  if (!Session) { Fail(Completion, NotConfigured()); return; }
  auto Properties = Args(); Properties->SetObjectField(TEXT("properties"), NuxieWire::Object(Options.Properties.ToJson())); Properties->SetObjectField(TEXT("propertiesSetOnce"), NuxieWire::Object(Options.PropertiesSetOnce.ToJson()));
  auto Arguments = Args(); Arguments->SetStringField(TEXT("customerId"), CustomerId); Arguments->SetStringField(TEXT("properties"), NuxieWire::Json(Properties));
  Session->ChangeIdentity(TEXT("identify"), Arguments, MoveTemp(Completion));
}
void UNuxieSubsystem::Reset(FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); if (Session) Session->ChangeIdentity(TEXT("reset"), Args(), MoveTemp(Completion)); else Fail(Completion, NotConfigured()); }
void UNuxieSubsystem::GetIdentity(FNuxieIdentityCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Session) { FNuxieSession::Defer([Completion]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieIdentity>::Failure(NotConfigured())); }); return; }
  Session->Call(TEXT("getIdentity"), Args(), false, [Completion](NuxieWire::FObject Value, FNuxieError Error) {
    FNuxieIdentity Identity;
    if (Error.Code == ENuxieErrorCode::None && !NuxieWire::Identity(Value, Identity)) Error = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid identity response."));
    Completion.ExecuteIfBound(Error.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieIdentity>::Success(Identity) : TNuxieResult<FNuxieIdentity>::Failure(Error));
  });
}
void UNuxieSubsystem::CheckFeature(const FString& FeatureId, const FNuxieFeatureQuery& Query, FNuxieFeatureCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(FeatureId) || Query.RequiredBalance < 1 || Query.RequiredBalance > MAX_int32) Error = Invalid(TEXT("A feature ID and positive 32-bit integer required balance are required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieFeatureAccess>::Failure(Error)); }); return; }
  auto Options = Args(); Options->SetNumberField(TEXT("requiredBalance"), static_cast<double>(Query.RequiredBalance)); Options->SetBoolField(TEXT("refresh"), Query.bRefresh);
  auto Arguments = Args(); Arguments->SetStringField(TEXT("featureId"), FeatureId); Arguments->SetStringField(TEXT("options"), NuxieWire::Json(Options));
  Session->Call(TEXT("hasFeature"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieFeatureAccess Access;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::Access(Value, Access)) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid feature response."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieFeatureAccess>::Success(Access) : TNuxieResult<FNuxieFeatureAccess>::Failure(Failure));
  });
}
void UNuxieSubsystem::SpendFeature(const FString& FeatureId, const FNuxieSpendCommand& Command, FNuxieSpendCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(FeatureId) || !Nonempty(Command.Operation) || Command.Amount < 1 || Command.Amount > MAX_int32) Error = Invalid(TEXT("Feature ID, saved operation ID, and positive 32-bit integer amount are required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieSpendResult>::Failure(Error)); }); return; }
  auto Options = Args(); Options->SetStringField(TEXT("operation"), Command.Operation); Options->SetNumberField(TEXT("amount"), static_cast<double>(Command.Amount));
  auto Arguments = Args(); Arguments->SetStringField(TEXT("featureId"), FeatureId); Arguments->SetStringField(TEXT("options"), NuxieWire::Json(Options));
  Session->Call(TEXT("spendFeature"), Arguments, true, [Completion, Command, FeatureId](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieSpendResult Result;
    if (Failure.Code == ENuxieErrorCode::None && (!NuxieWire::SpendResult(Value, Result) || Result.FeatureId != FeatureId || Result.Operation != Command.Operation || Result.Amount != Command.Amount)) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Spend result does not match the admitted operation."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieSpendResult>::Success(Result) : TNuxieResult<FNuxieSpendResult>::Failure(Failure));
  });
}
void UNuxieSubsystem::RefreshFeatures(FNuxieRefreshFeaturesCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Session) { FNuxieSession::Defer([Completion]() { Completion.ExecuteIfBound(TNuxieResult<FNuxieFeatureCollection>::Failure(NotConfigured())); }); return; }
  Session->Call(TEXT("refreshFeatures"), Args(), false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    FNuxieFeatureCollection Features;
    if (Failure.Code == ENuxieErrorCode::None && !NuxieWire::FeatureCollection(Value, Features)) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid features response."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<FNuxieFeatureCollection>::Success(Features) : TNuxieResult<FNuxieFeatureCollection>::Failure(Failure));
  });
}
void UNuxieSubsystem::Trigger(const FString& EventName, const FNuxieProperties& Properties, FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  if (!Nonempty(EventName) || EventName.StartsWith(TEXT("$"))) { Fail(Completion, Invalid(TEXT("Use a nonempty customer event name without the reserved $ prefix."))); return; }
  if (!Session) { Fail(Completion, NotConfigured()); return; }
  auto Arguments = Args(); Arguments->SetStringField(TEXT("event"), EventName); Arguments->SetStringField(TEXT("properties"), Properties.ToJson());
  Session->Call(TEXT("trigger"), Arguments, false, VoidReply(MoveTemp(Completion)));
}
void UNuxieSubsystem::Dismiss(FNuxieCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion)); if (Session) Session->Call(TEXT("dismiss"), Args(), false, VoidReply(MoveTemp(Completion))); else Fail(Completion, NotConfigured()); }
void UNuxieSubsystem::Navigate(const FString& Url, FNuxieNavigateCompletion Completion) {
  Completion = GuardCompletion(MoveTemp(Completion));
  FNuxieError Error;
  if (!Nonempty(Url)) Error = Invalid(TEXT("A nonempty navigation URL is required."));
  else if (!Session) Error = NotConfigured();
  if (Error.Code != ENuxieErrorCode::None) { FNuxieSession::Defer([Completion, Error]() { Completion.ExecuteIfBound(TNuxieResult<bool>::Failure(Error)); }); return; }
  auto Arguments = Args(); Arguments->SetStringField(TEXT("url"), Url);
  Session->Call(TEXT("navigate"), Arguments, false, [Completion](NuxieWire::FObject Value, FNuxieError Failure) {
    bool bHandled = false;
    if (Failure.Code == ENuxieErrorCode::None && (!Value || !Value->TryGetBoolField(TEXT("handled"), bHandled))) Failure = NuxieWire::Error(ENuxieErrorCode::InvalidResponse, TEXT("Invalid navigate response."));
    Completion.ExecuteIfBound(Failure.Code == ENuxieErrorCode::None ? TNuxieResult<bool>::Success(bHandled) : TNuxieResult<bool>::Failure(Failure));
  });
}
FNuxieStatus UNuxieSubsystem::GetStatus() const { return Session ? Session->Status : FNuxieStatus(); }
FNuxieFeatureSnapshot UNuxieSubsystem::GetFeatureSnapshot() const { return Session ? Session->Features : FNuxieFeatureSnapshot(); }
FNuxieFeatureState UNuxieSubsystem::GetFeatureState(const FString& FeatureId) const {
  return GetFeatureSnapshot().Select(FeatureId);
}
void UNuxieSubsystem::InvalidateCheckout() {
  for (auto Request : Purchases) if (Request) Request->bPending = false;
  for (auto Request : Restores) if (Request) Request->bPending = false;
  Purchases.Reset(); Restores.Reset();
}
