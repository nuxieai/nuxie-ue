#pragma once
#include "CoreMinimal.h"

namespace NuxJson
{
enum class EKind : uint8
{
  Null,
  Bool,
  Number,
  String,
  Array,
  Object,
};

struct FValue
{
  EKind Kind = EKind::Null;
  bool BoolVal = false;
  FString StringVal;
  TArray<FValue> ArrayVal;
  TArray<TPair<FString, FValue>> ObjectVal;
};

bool Parse(const FString& Text, FValue& OutValue, FString& OutError, int32 MaxDepth = 192);
bool TryParseStrictInt64Token(const FString& Raw, int64& OutValue);
bool TryParseFiniteDoubleToken(const FString& Raw, double& OutValue);
const FValue* FindFieldCaseSensitive(const FValue& Obj, const TCHAR* Key);
void AppendEscapedString(FString& Out, const FString& Str);
bool NormalizeTaggedValue(const FValue& Input, int32 Depth, FString& OutCompactJson, FString& OutError);
bool ParseAndNormalizeTaggedJson(const FString& InTaggedJson, FString& OutCompactJson, FString& OutError);
} // namespace NuxJson
