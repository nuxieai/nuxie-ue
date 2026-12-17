#include "NuxTypes.h"
#include "NuxJson.h"
#include "NuxSubsystem.h"
#include "NuxieWire.h"

namespace NuxJson
{
namespace
{
constexpr int32 MaxNuxValueDepth = 64;

bool IsWhitespace(TCHAR Ch)
{
  return Ch == TEXT(' ') || Ch == TEXT('\t') || Ch == TEXT('\r') || Ch == TEXT('\n');
}

bool ParseHex4(const TCHAR* Ptr, uint16& OutVal)
{
  uint16 Val = 0;
  for (int32 i = 0; i < 4; ++i)
  {
    const TCHAR Ch = Ptr[i];
    uint16 Digit = 0;
    if (Ch >= TEXT('0') && Ch <= TEXT('9')) Digit = static_cast<uint16>(Ch - TEXT('0'));
    else if (Ch >= TEXT('a') && Ch <= TEXT('f')) Digit = static_cast<uint16>(10 + (Ch - TEXT('a')));
    else if (Ch >= TEXT('A') && Ch <= TEXT('F')) Digit = static_cast<uint16>(10 + (Ch - TEXT('A')));
    else return false;
    Val = static_cast<uint16>((Val << 4) | Digit);
  }
  OutVal = Val;
  return true;
}

class FParser
{
  const TCHAR* Data;
  int32 Len;
  int32 Pos = 0;
  int32 MaxDepth;
  FString& Error;

public:
  FParser(const FString& Text, int32 InMaxDepth, FString& InError)
    : Data(*Text), Len(Text.Len()), MaxDepth(InMaxDepth), Error(InError) {}

  void SkipWhitespace()
  {
    while (Pos < Len && IsWhitespace(Data[Pos])) ++Pos;
  }

  bool ParseRoot(FValue& Out)
  {
    SkipWhitespace();
    if (!ParseValue(Out, 0)) return false;
    SkipWhitespace();
    if (Pos != Len)
    {
      Error = TEXT("Unexpected trailing characters in JSON input.");
      return false;
    }
    return true;
  }

private:
  bool ParseValue(FValue& Out, int32 Depth)
  {
    if (Depth > MaxDepth)
    {
      Error = TEXT("JSON exceeds maximum nesting depth.");
      return false;
    }
    SkipWhitespace();
    if (Pos >= Len)
    {
      Error = TEXT("Unexpected end of JSON input.");
      return false;
    }
    const TCHAR Ch = Data[Pos];
    if (Ch == TEXT('{')) return ParseObject(Out, Depth);
    if (Ch == TEXT('[')) return ParseArray(Out, Depth);
    if (Ch == TEXT('"'))
    {
      Out.Kind = EKind::String;
      return ParseString(Out.StringVal);
    }
    if (Ch == TEXT('t')) return ParseLiteral(TEXT("true"), 4, EKind::Bool, true, Out);
    if (Ch == TEXT('f')) return ParseLiteral(TEXT("false"), 5, EKind::Bool, false, Out);
    if (Ch == TEXT('n')) return ParseLiteral(TEXT("null"), 4, EKind::Null, false, Out);
    if (Ch == TEXT('-') || (Ch >= TEXT('0') && Ch <= TEXT('9'))) return ParseNumber(Out);
    Error = TEXT("Unexpected character in JSON input.");
    return false;
  }

  bool ParseLiteral(const TCHAR* Lit, int32 LitLen, EKind Kind, bool BoolVal, FValue& Out)
  {
    if (Pos + LitLen > Len)
    {
      Error = TEXT("Unexpected end of JSON literal.");
      return false;
    }
    for (int32 i = 0; i < LitLen; ++i)
    {
      if (Data[Pos + i] != Lit[i])
      {
        Error = TEXT("Invalid JSON literal.");
        return false;
      }
    }
    Pos += LitLen;
    Out.Kind = Kind;
    Out.BoolVal = BoolVal;
    return true;
  }

  bool ParseString(FString& Out)
  {
    if (Pos >= Len || Data[Pos] != TEXT('"'))
    {
      Error = TEXT("Expected opening quote for JSON string.");
      return false;
    }
    ++Pos;
    Out.Reset();
    while (Pos < Len)
    {
      const TCHAR Ch = Data[Pos++];
      if (Ch == TEXT('"')) return true;
      if (static_cast<uint32>(Ch) < 0x20u)
      {
        Error = TEXT("Unescaped control character in JSON string.");
        return false;
      }
      if (Ch != TEXT('\\'))
      {
        Out.AppendChar(Ch);
        continue;
      }
      if (Pos >= Len)
      {
        Error = TEXT("Unterminated escape sequence in JSON string.");
        return false;
      }
      const TCHAR Esc = Data[Pos++];
      switch (Esc)
      {
        case TEXT('"'): Out.AppendChar(TEXT('"')); break;
        case TEXT('\\'): Out.AppendChar(TEXT('\\')); break;
        case TEXT('/'): Out.AppendChar(TEXT('/')); break;
        case TEXT('b'): Out.AppendChar(TEXT('\b')); break;
        case TEXT('f'): Out.AppendChar(TEXT('\f')); break;
        case TEXT('n'): Out.AppendChar(TEXT('\n')); break;
        case TEXT('r'): Out.AppendChar(TEXT('\r')); break;
        case TEXT('t'): Out.AppendChar(TEXT('\t')); break;
        case TEXT('u'):
        {
          if (Pos + 4 > Len)
          {
            Error = TEXT("Incomplete unicode escape in JSON string.");
            return false;
          }
          uint16 Unit = 0;
          if (!ParseHex4(Data + Pos, Unit))
          {
            Error = TEXT("Invalid unicode escape in JSON string.");
            return false;
          }
          if (Unit == 0)
          {
            Error = TEXT("Null character escape '\\u0000' is not supported in Unreal FString JSON values.");
            return false;
          }
          Pos += 4;
          if (Unit >= 0xD800u && Unit <= 0xDBFFu)
          {
            if (Pos + 6 <= Len && Data[Pos] == TEXT('\\') && Data[Pos + 1] == TEXT('u'))
            {
              uint16 Low = 0;
              if (ParseHex4(Data + Pos + 2, Low) && Low >= 0xDC00u && Low <= 0xDFFFu)
              {
                Pos += 6;
                if constexpr (sizeof(TCHAR) == 2)
                {
                  Out.AppendChar(static_cast<TCHAR>(Unit));
                  Out.AppendChar(static_cast<TCHAR>(Low));
                }
                else
                {
                  const uint32 CodePoint = 0x10000u
                    + ((static_cast<uint32>(Unit - 0xD800u) << 10) | static_cast<uint32>(Low - 0xDC00u));
                  Out.AppendChar(static_cast<TCHAR>(CodePoint));
                }
                break;
              }
            }
          }
          Out.AppendChar(static_cast<TCHAR>(Unit));
          break;
        }
        default:
          Error = TEXT("Invalid escape sequence in JSON string.");
          return false;
      }
    }
    Error = TEXT("Unterminated JSON string.");
    return false;
  }

  bool ParseNumber(FValue& Out)
  {
    const int32 Start = Pos;
    if (Pos < Len && Data[Pos] == TEXT('-')) ++Pos;
    if (Pos >= Len)
    {
      Error = TEXT("Invalid JSON number.");
      return false;
    }
    if (Data[Pos] == TEXT('0'))
    {
      ++Pos;
    }
    else if (Data[Pos] >= TEXT('1') && Data[Pos] <= TEXT('9'))
    {
      while (Pos < Len && Data[Pos] >= TEXT('0') && Data[Pos] <= TEXT('9')) ++Pos;
    }
    else
    {
      Error = TEXT("Invalid JSON number.");
      return false;
    }
    if (Pos < Len && Data[Pos] == TEXT('.'))
    {
      ++Pos;
      if (Pos >= Len || Data[Pos] < TEXT('0') || Data[Pos] > TEXT('9'))
      {
        Error = TEXT("Invalid fractional JSON number.");
        return false;
      }
      while (Pos < Len && Data[Pos] >= TEXT('0') && Data[Pos] <= TEXT('9')) ++Pos;
    }
    if (Pos < Len && (Data[Pos] == TEXT('e') || Data[Pos] == TEXT('E')))
    {
      ++Pos;
      if (Pos < Len && (Data[Pos] == TEXT('+') || Data[Pos] == TEXT('-'))) ++Pos;
      if (Pos >= Len || Data[Pos] < TEXT('0') || Data[Pos] > TEXT('9'))
      {
        Error = TEXT("Invalid exponent in JSON number.");
        return false;
      }
      while (Pos < Len && Data[Pos] >= TEXT('0') && Data[Pos] <= TEXT('9')) ++Pos;
    }
    Out.Kind = EKind::Number;
    Out.StringVal = FString::ConstructFromPtrSize(Data + Start, Pos - Start);
    return true;
  }

  bool ParseArray(FValue& Out, int32 Depth)
  {
    ++Pos; // '['
    Out.Kind = EKind::Array;
    Out.ArrayVal.Reset();
    SkipWhitespace();
    if (Pos < Len && Data[Pos] == TEXT(']'))
    {
      ++Pos;
      return true;
    }
    while (true)
    {
      FValue Elem;
      if (!ParseValue(Elem, Depth + 1)) return false;
      Out.ArrayVal.Add(MoveTemp(Elem));
      SkipWhitespace();
      if (Pos >= Len)
      {
        Error = TEXT("Unterminated JSON array.");
        return false;
      }
      if (Data[Pos] == TEXT(']'))
      {
        ++Pos;
        return true;
      }
      if (Data[Pos] != TEXT(','))
      {
        Error = TEXT("Expected ',' or ']' in JSON array.");
        return false;
      }
      ++Pos;
    }
  }

  bool ParseObject(FValue& Out, int32 Depth)
  {
    ++Pos; // '{'
    Out.Kind = EKind::Object;
    Out.ObjectVal.Reset();
    SkipWhitespace();
    if (Pos < Len && Data[Pos] == TEXT('}'))
    {
      ++Pos;
      return true;
    }
    while (true)
    {
      SkipWhitespace();
      FString Key;
      if (!ParseString(Key)) return false;
      SkipWhitespace();
      if (Pos >= Len || Data[Pos] != TEXT(':'))
      {
        Error = TEXT("Expected ':' after JSON object key.");
        return false;
      }
      ++Pos;
      FValue Val;
      if (!ParseValue(Val, Depth + 1)) return false;
      Out.ObjectVal.Emplace(MoveTemp(Key), MoveTemp(Val));
      SkipWhitespace();
      if (Pos >= Len)
      {
        Error = TEXT("Unterminated JSON object.");
        return false;
      }
      if (Data[Pos] == TEXT('}'))
      {
        ++Pos;
        return true;
      }
      if (Data[Pos] != TEXT(','))
      {
        Error = TEXT("Expected ',' or '}' in JSON object.");
        return false;
      }
      ++Pos;
    }
  }
};
} // namespace

bool Parse(const FString& Text, FValue& OutValue, FString& OutError, int32 MaxDepth)
{
  FParser Parser(Text, MaxDepth, OutError);
  return Parser.ParseRoot(OutValue);
}

bool TryParseStrictInt64Token(const FString& Raw, int64& OutValue)
{
  if (Raw.IsEmpty()) return false;
  int32 Index = 0;
  bool bNeg = false;
  if (Raw[0] == TEXT('-'))
  {
    bNeg = true;
    Index = 1;
  }
  if (Index >= Raw.Len()) return false;
  if (Raw[Index] == TEXT('0') && Index + 1 < Raw.Len()) return false;
  uint64 Acc = 0;
  const uint64 Limit = bNeg ? (static_cast<uint64>(MAX_int64) + 1ULL) : static_cast<uint64>(MAX_int64);
  for (; Index < Raw.Len(); ++Index)
  {
    const TCHAR Ch = Raw[Index];
    if (Ch < TEXT('0') || Ch > TEXT('9')) return false;
    const uint64 Digit = static_cast<uint64>(Ch - TEXT('0'));
    if (Acc > (Limit - Digit) / 10ULL) return false;
    Acc = Acc * 10ULL + Digit;
  }
  if (bNeg)
  {
    OutValue = (Acc == static_cast<uint64>(MAX_int64) + 1ULL) ? MIN_int64 : -static_cast<int64>(Acc);
  }
  else
  {
    OutValue = static_cast<int64>(Acc);
  }
  return true;
}

bool TryParseFiniteDoubleToken(const FString& Raw, double& OutValue)
{
  if (Raw.IsEmpty()) return false;
  const double Value = FCString::Atod(*Raw);
  if (!FMath::IsFinite(Value)) return false;
  OutValue = Value;
  return true;
}

const FValue* FindFieldCaseSensitive(const FValue& Obj, const TCHAR* Key)
{
  if (Obj.Kind != EKind::Object) return nullptr;
  const FValue* Found = nullptr;
  for (const auto& Pair : Obj.ObjectVal)
  {
    if (Pair.Key.Equals(Key, ESearchCase::CaseSensitive))
    {
      Found = &Pair.Value;
    }
  }
  return Found;
}

void AppendEscapedString(FString& Out, const FString& Str)
{
  Out.AppendChar(TEXT('"'));
  for (const TCHAR Ch : Str)
  {
    switch (Ch)
    {
      case TEXT('"'): Out.Append(TEXT("\\\"")); break;
      case TEXT('\\'): Out.Append(TEXT("\\\\")); break;
      case TEXT('\b'): Out.Append(TEXT("\\b")); break;
      case TEXT('\f'): Out.Append(TEXT("\\f")); break;
      case TEXT('\n'): Out.Append(TEXT("\\n")); break;
      case TEXT('\r'): Out.Append(TEXT("\\r")); break;
      case TEXT('\t'): Out.Append(TEXT("\\t")); break;
      default:
        if (static_cast<uint32>(Ch) < 0x20u)
        {
          Out.Append(FString::Printf(TEXT("\\u%04x"), static_cast<uint32>(Ch)));
        }
        else
        {
          Out.AppendChar(Ch);
        }
        break;
    }
  }
  Out.AppendChar(TEXT('"'));
}

bool NormalizeTaggedValue(const FValue& Input, int32 Depth, FString& OutCompactJson, FString& OutError)
{
  if (Depth > MaxNuxValueDepth)
  {
    OutError = TEXT("NuxValue exceeds maximum nesting depth.");
    return false;
  }
  if (Input.Kind != EKind::Object)
  {
    OutError = TEXT("Expected tagged NuxValue JSON object.");
    return false;
  }
  const FValue* TagField = FindFieldCaseSensitive(Input, TEXT("t"));
  if (!TagField || TagField->Kind != EKind::String)
  {
    OutError = TEXT("Missing string tagged NuxValue 't' discriminator.");
    return false;
  }
  const FString& Tag = TagField->StringVal;
  if (Tag.Equals(TEXT("null"), ESearchCase::CaseSensitive))
  {
    OutCompactJson = TEXT("{\"t\":\"null\"}");
    return true;
  }

  const FValue* ValueField = FindFieldCaseSensitive(Input, TEXT("v"));
  if (!ValueField)
  {
    OutError = FString::Printf(TEXT("Missing 'v' field for '%s' NuxValue."), *Tag);
    return false;
  }

  if (Tag.Equals(TEXT("bool"), ESearchCase::CaseSensitive))
  {
    if (ValueField->Kind != EKind::Bool)
    {
      OutError = TEXT("Expected boolean 'v' for bool NuxValue.");
      return false;
    }
    OutCompactJson = ValueField->BoolVal ? TEXT("{\"t\":\"bool\",\"v\":true}") : TEXT("{\"t\":\"bool\",\"v\":false}");
    return true;
  }
  if (Tag.Equals(TEXT("number"), ESearchCase::CaseSensitive))
  {
    if (ValueField->Kind != EKind::Number)
    {
      OutError = TEXT("Expected finite number 'v' for number NuxValue.");
      return false;
    }
    double Value = 0.0;
    if (!TryParseFiniteDoubleToken(ValueField->StringVal, Value))
    {
      OutError = TEXT("Expected finite number 'v' for number NuxValue.");
      return false;
    }
    const FString NumJson = NuxieWire::JsonValue(MakeShared<FJsonValueNumber>(Value));
    if (NumJson.IsEmpty())
    {
      OutError = TEXT("Failed to serialize finite number for number NuxValue.");
      return false;
    }
    OutCompactJson = TEXT("{\"t\":\"number\",\"v\":") + NumJson + TEXT("}");
    return true;
  }
  if (Tag.Equals(TEXT("string"), ESearchCase::CaseSensitive))
  {
    if (ValueField->Kind != EKind::String)
    {
      OutError = TEXT("Expected string 'v' for string NuxValue.");
      return false;
    }
    OutCompactJson = TEXT("{\"t\":\"string\",\"v\":");
    AppendEscapedString(OutCompactJson, ValueField->StringVal);
    OutCompactJson.AppendChar(TEXT('}'));
    return true;
  }
  if (Tag.Equals(TEXT("duration_ms"), ESearchCase::CaseSensitive) || Tag.Equals(TEXT("moment_ms"), ESearchCase::CaseSensitive))
  {
    int64 Value = 0;
    if (ValueField->Kind != EKind::Number || !TryParseStrictInt64Token(ValueField->StringVal, Value))
    {
      OutError = TEXT("Expected lossless 64-bit integer milliseconds 'v' for temporal NuxValue.");
      return false;
    }
    OutCompactJson = TEXT("{\"t\":\"") + Tag + TEXT("\",\"v\":") + LexToString(Value) + TEXT("}");
    return true;
  }
  if (Tag.Equals(TEXT("list"), ESearchCase::CaseSensitive))
  {
    if (ValueField->Kind != EKind::Array)
    {
      OutError = TEXT("Expected array 'v' for list NuxValue.");
      return false;
    }
    FString Out = TEXT("{\"t\":\"list\",\"v\":[");
    for (int32 i = 0; i < ValueField->ArrayVal.Num(); ++i)
    {
      FString NormElem;
      if (!NormalizeTaggedValue(ValueField->ArrayVal[i], Depth + 1, NormElem, OutError)) return false;
      if (i > 0) Out.AppendChar(TEXT(','));
      Out.Append(NormElem);
    }
    Out.Append(TEXT("]}"));
    OutCompactJson = MoveTemp(Out);
    return true;
  }
  if (Tag.Equals(TEXT("record"), ESearchCase::CaseSensitive))
  {
    if (ValueField->Kind != EKind::Object)
    {
      OutError = TEXT("Expected object 'v' for record NuxValue.");
      return false;
    }
    // Preserve case-distinct keys (e.g. "id" and "ID"); collapse only identical case-sensitive keys (last wins).
    TArray<TPair<FString, const FValue*>> Entries;
    Entries.Reserve(ValueField->ObjectVal.Num());
    for (const auto& Pair : ValueField->ObjectVal)
    {
      bool bUpdated = false;
      for (auto& Existing : Entries)
      {
        if (Existing.Key.Equals(Pair.Key, ESearchCase::CaseSensitive))
        {
          Existing.Value = &Pair.Value;
          bUpdated = true;
          break;
        }
      }
      if (!bUpdated)
      {
        Entries.Emplace(Pair.Key, &Pair.Value);
      }
    }
    Entries.Sort([](const TPair<FString, const FValue*>& A, const TPair<FString, const FValue*>& B) {
      return A.Key.Compare(B.Key, ESearchCase::CaseSensitive) < 0;
    });
    FString Out = TEXT("{\"t\":\"record\",\"v\":{");
    for (int32 i = 0; i < Entries.Num(); ++i)
    {
      FString NormChild;
      if (!NormalizeTaggedValue(*Entries[i].Value, Depth + 1, NormChild, OutError)) return false;
      if (i > 0) Out.AppendChar(TEXT(','));
      AppendEscapedString(Out, Entries[i].Key);
      Out.AppendChar(TEXT(':'));
      Out.Append(NormChild);
    }
    Out.Append(TEXT("}}"));
    OutCompactJson = MoveTemp(Out);
    return true;
  }
  OutError = FString::Printf(TEXT("Unknown tagged NuxValue tag '%s'."), *Tag);
  return false;
}

bool ParseAndNormalizeTaggedJson(const FString& InTaggedJson, FString& OutCompactJson, FString& OutError)
{
  FValue Root;
  if (!Parse(InTaggedJson, Root, OutError)) return false;
  return NormalizeTaggedValue(Root, 0, OutCompactJson, OutError);
}
} // namespace NuxJson

FNuxTrustPolicy FNuxTrustPolicy::AppBundle()
{
  FNuxTrustPolicy Policy;
  Policy.Kind = ENuxTrustPolicyKind::AppBundle;
  return Policy;
}

FNuxTrustPolicy FNuxTrustPolicy::Development(bool bInAllowLoopbackHttp)
{
  FNuxTrustPolicy Policy;
  Policy.Kind = ENuxTrustPolicyKind::Development;
  Policy.bAllowLoopbackHttp = bInAllowLoopbackHttp;
  return Policy;
}

FNuxTrustPolicy FNuxTrustPolicy::UnsignedRemoteUnsafe()
{
  FNuxTrustPolicy Policy;
  Policy.Kind = ENuxTrustPolicyKind::UnsignedRemoteUnsafe;
  return Policy;
}

FNuxTrustPolicy FNuxTrustPolicy::Signed(const TArray<FNuxPublicKey>& InPublicKeys, const FString& InBundleId)
{
  FNuxTrustPolicy Policy;
  Policy.Kind = ENuxTrustPolicyKind::Signed;
  Policy.PublicKeys = InPublicKeys;
  Policy.BundleId = InBundleId;
  return Policy;
}

FNuxSource FNuxSource::AppBundle(const FString& Name)
{
  FNuxSource Source;
  Source.Kind = ENuxSourceKind::AppBundle;
  Source.Location = Name;
  Source.Trust = FNuxTrustPolicy::AppBundle();
  return Source;
}

FNuxSource FNuxSource::Directory(const FString& Path, const FNuxTrustPolicy& InTrust)
{
  FNuxSource Source;
  Source.Kind = ENuxSourceKind::Directory;
  Source.Location = Path;
  Source.Trust = InTrust;
  return Source;
}

FNuxSource FNuxSource::Archive(const FString& Path, const FNuxTrustPolicy& InTrust)
{
  FNuxSource Source;
  Source.Kind = ENuxSourceKind::Archive;
  Source.Location = Path;
  Source.Trust = InTrust;
  return Source;
}

FNuxSource FNuxSource::Remote(const FString& Url, const FNuxTrustPolicy& InTrust, ENuxCachePolicy InCachePolicy)
{
  FNuxSource Source;
  Source.Kind = ENuxSourceKind::Remote;
  Source.Location = Url;
  Source.Trust = InTrust;
  Source.CachePolicy = InCachePolicy;
  return Source;
}

FNuxValue FNuxValue::Null()
{
  FNuxValue Value;
  Value.TaggedJson = TEXT("{\"t\":\"null\"}");
  return Value;
}

FNuxValue FNuxValue::Bool(bool Value)
{
  FNuxValue Out;
  Out.TaggedJson = Value ? TEXT("{\"t\":\"bool\",\"v\":true}") : TEXT("{\"t\":\"bool\",\"v\":false}");
  return Out;
}

bool FNuxValue::TryNumber(double Value, FNuxValue& OutValue, FString& Error)
{
  if (!FMath::IsFinite(Value))
  {
    Error = TEXT("NuxValue number must be finite.");
    return false;
  }
  const FString NumJson = NuxieWire::JsonValue(MakeShared<FJsonValueNumber>(Value));
  if (NumJson.IsEmpty())
  {
    Error = TEXT("Failed to serialize finite number.");
    return false;
  }
  OutValue.TaggedJson = TEXT("{\"t\":\"number\",\"v\":") + NumJson + TEXT("}");
  return true;
}

FNuxValue FNuxValue::String(const FString& Value)
{
  FNuxValue Out;
  Out.TaggedJson = TEXT("{\"t\":\"string\",\"v\":");
  NuxJson::AppendEscapedString(Out.TaggedJson, Value);
  Out.TaggedJson.AppendChar(TEXT('}'));
  return Out;
}

FNuxValue FNuxValue::DurationMilliseconds(int64 Milliseconds)
{
  FNuxValue Out;
  Out.TaggedJson = TEXT("{\"t\":\"duration_ms\",\"v\":") + LexToString(Milliseconds) + TEXT("}");
  return Out;
}

FNuxValue FNuxValue::MomentMilliseconds(int64 Milliseconds)
{
  FNuxValue Out;
  Out.TaggedJson = TEXT("{\"t\":\"moment_ms\",\"v\":") + LexToString(Milliseconds) + TEXT("}");
  return Out;
}

bool FNuxValue::TryList(const TArray<FNuxValue>& Items, FNuxValue& OutValue, FString& Error)
{
  FString Combined = TEXT("{\"t\":\"list\",\"v\":[");
  for (int32 i = 0; i < Items.Num(); ++i)
  {
    if (i > 0) Combined.AppendChar(TEXT(','));
    Combined.Append(Items[i].ToTaggedJson());
  }
  Combined.Append(TEXT("]}"));
  return TryParseTaggedJson(Combined, OutValue, Error);
}

bool FNuxValue::TryRecord(const TMap<FString, FNuxValue>& Fields, FNuxValue& OutValue, FString& Error)
{
  FString Combined = TEXT("{\"t\":\"record\",\"v\":{");
  bool bFirst = true;
  for (const auto& Pair : Fields)
  {
    if (!bFirst) Combined.AppendChar(TEXT(','));
    bFirst = false;
    NuxJson::AppendEscapedString(Combined, Pair.Key);
    Combined.AppendChar(TEXT(':'));
    Combined.Append(Pair.Value.ToTaggedJson());
  }
  Combined.Append(TEXT("}}"));
  return TryParseTaggedJson(Combined, OutValue, Error);
}

bool FNuxValue::TryParseTaggedJson(const FString& InTaggedJson, FNuxValue& OutValue, FString& Error)
{
  FString Canonical;
  if (!NuxJson::ParseAndNormalizeTaggedJson(InTaggedJson, Canonical, Error)) return false;
  OutValue.TaggedJson = MoveTemp(Canonical);
  return true;
}

ENuxValueKind FNuxValue::GetKind() const
{
  NuxJson::FValue Root;
  FString Ignored;
  if (!NuxJson::Parse(TaggedJson, Root, Ignored)) return ENuxValueKind::Null;
  const NuxJson::FValue* TagField = NuxJson::FindFieldCaseSensitive(Root, TEXT("t"));
  if (!TagField || TagField->Kind != NuxJson::EKind::String) return ENuxValueKind::Null;
  const FString& Tag = TagField->StringVal;
  if (Tag.Equals(TEXT("bool"), ESearchCase::CaseSensitive)) return ENuxValueKind::Bool;
  if (Tag.Equals(TEXT("number"), ESearchCase::CaseSensitive)) return ENuxValueKind::Number;
  if (Tag.Equals(TEXT("string"), ESearchCase::CaseSensitive)) return ENuxValueKind::String;
  if (Tag.Equals(TEXT("duration_ms"), ESearchCase::CaseSensitive)) return ENuxValueKind::DurationMilliseconds;
  if (Tag.Equals(TEXT("moment_ms"), ESearchCase::CaseSensitive)) return ENuxValueKind::MomentMilliseconds;
  if (Tag.Equals(TEXT("list"), ESearchCase::CaseSensitive)) return ENuxValueKind::List;
  if (Tag.Equals(TEXT("record"), ESearchCase::CaseSensitive)) return ENuxValueKind::Record;
  return ENuxValueKind::Null;
}

FNuxCallResult FNuxCallResult::Ok()
{
  FNuxCallResult Result;
  Result.Kind = ENuxCallResultKind::Ok;
  return Result;
}

FNuxCallResult FNuxCallResult::OkWithValue(const FNuxValue& InValue)
{
  FNuxCallResult Result;
  Result.Kind = ENuxCallResultKind::Ok;
  Result.bHasValue = true;
  Result.Value = InValue;
  return Result;
}

FNuxCallResult FNuxCallResult::Fields(const TArray<FNuxValue>& InValues)
{
  FNuxCallResult Result;
  Result.Kind = ENuxCallResultKind::Fields;
  Result.FieldValues = InValues;
  return Result;
}

FNuxCallResult FNuxCallResult::Failure(const FString& InReason, const FString& InMessage, ENuxFailureCode InCode)
{
  FNuxCallResult Result;
  Result.Kind = ENuxCallResultKind::Failure;
  Result.FailureCode = InCode;
  Result.Reason = InReason.IsEmpty() ? TEXT("extern_failed") : InReason;
  Result.Message = InMessage.IsEmpty() ? TEXT("Extern handler failed.") : InMessage;
  return Result;
}

FNuxOutcome FNuxOutcome::Exited()
{
  FNuxOutcome Out;
  Out.Kind = ENuxOutcomeKind::Exited;
  return Out;
}

FNuxOutcome FNuxOutcome::Dismissed(const FString& InReason)
{
  FNuxOutcome Out;
  Out.Kind = ENuxOutcomeKind::Dismissed;
  Out.Reason = InReason;
  return Out;
}

FNuxOutcome FNuxOutcome::Failed(const FString& InCode, const FString& InMessage)
{
  FNuxOutcome Out;
  Out.Kind = ENuxOutcomeKind::Failed;
  Out.ErrorCode = InCode.IsEmpty() ? TEXT("error") : InCode;
  Out.ErrorMessage = InMessage.IsEmpty() ? TEXT("Standalone Nux execution failed.") : InMessage;
  return Out;
}

bool UNuxExternRequest::IsPending() const
{
  return bPending && Subsystem.IsValid() && Subsystem->IsRequestPending(RequestId);
}

bool UNuxExternRequest::Complete(const FNuxCallResult& Result)
{
  if (!bPending || !Subsystem.IsValid()) return false;
  if (!Subsystem->CompleteExternRequest(RequestId, Result))
  {
    bPending = Subsystem->IsRequestPending(RequestId);
    return false;
  }
  bPending = false;
  return true;
}

bool UNuxStoreProductRequest::IsPending() const
{
  return bPending && Subsystem.IsValid() && Subsystem->IsRequestPending(RequestId);
}

bool UNuxStoreProductRequest::CompleteFound(const FNuxStoreProduct& Product)
{
  if (!bPending || !Subsystem.IsValid()) return false;
  if (!Subsystem->CompleteStoreProductFound(RequestId, Product))
  {
    bPending = Subsystem->IsRequestPending(RequestId);
    return false;
  }
  bPending = false;
  return true;
}

bool UNuxStoreProductRequest::CompleteNotFound()
{
  if (!bPending || !Subsystem.IsValid()) return false;
  if (!Subsystem->CompleteStoreProductNotFound(RequestId))
  {
    bPending = Subsystem->IsRequestPending(RequestId);
    return false;
  }
  bPending = false;
  return true;
}

bool UNuxStoreProductRequest::CompleteError(ENuxStoreErrorCode Code, const FString& Message)
{
  if (!bPending || !Subsystem.IsValid()) return false;
  if (!Subsystem->CompleteStoreProductError(RequestId, Code, Message))
  {
    bPending = Subsystem->IsRequestPending(RequestId);
    return false;
  }
  bPending = false;
  return true;
}

bool UNuxStoreHasRequest::IsPending() const
{
  return bPending && Subsystem.IsValid() && Subsystem->IsRequestPending(RequestId);
}

bool UNuxStoreHasRequest::Complete(bool bOwned)
{
  if (!bPending || !Subsystem.IsValid()) return false;
  if (!Subsystem->CompleteStoreHas(RequestId, bOwned))
  {
    bPending = Subsystem->IsRequestPending(RequestId);
    return false;
  }
  bPending = false;
  return true;
}

bool UNuxStoreHasRequest::CompleteError(ENuxStoreErrorCode Code, const FString& Message)
{
  if (!bPending || !Subsystem.IsValid()) return false;
  if (!Subsystem->CompleteStoreHasError(RequestId, Code, Message))
  {
    bPending = Subsystem->IsRequestPending(RequestId);
    return false;
  }
  bPending = false;
  return true;
}

bool UNuxStoreStatusRequest::IsPending() const
{
  return bPending && Subsystem.IsValid() && Subsystem->IsRequestPending(RequestId);
}

bool UNuxStoreStatusRequest::Complete(ENuxStorePurchaseStatus Status)
{
  if (!bPending || !Subsystem.IsValid()) return false;
  if (!Subsystem->CompleteStoreStatus(RequestId, Status))
  {
    bPending = Subsystem->IsRequestPending(RequestId);
    return false;
  }
  bPending = false;
  return true;
}

void INuxStoreDelegate::BeginFetchProduct_Implementation(UNuxStoreProductRequest* Request)
{
  if (Request) Request->CompleteNotFound();
}

void INuxStoreDelegate::BeginCheckEntitlement_Implementation(UNuxStoreHasRequest* Request)
{
  if (Request) Request->Complete(false);
}

void INuxStoreDelegate::BeginPurchase_Implementation(UNuxStoreStatusRequest* Request)
{
  if (Request) Request->Complete(ENuxStorePurchaseStatus::Failed);
}

void INuxStoreDelegate::BeginRestore_Implementation(UNuxStoreStatusRequest* Request)
{
  if (Request) Request->Complete(ENuxStorePurchaseStatus::Failed);
}

void INuxExternHandlerInterface::HandleExternCall_Implementation(UNuxExternRequest* Request)
{
  if (Request) Request->CompleteFailure(TEXT("unhandled_extern"), TEXT("No extern handler implemented."), ENuxFailureCode::Refused);
}

void UNuxPresentationHandle::UpdateResources(const TMap<FString, FNuxValue>& Resources)
{
  if (!bHasOutcome && Subsystem.IsValid()) Subsystem->UpdateSessionResources(SessionId, Resources);
}

void UNuxPresentationHandle::SetResource(const FString& Name, const FNuxValue& Value)
{
  if (!bHasOutcome && Subsystem.IsValid())
  {
    TMap<FString, FNuxValue> Single;
    Single.Add(Name, Value);
    Subsystem->UpdateSessionResources(SessionId, Single);
  }
}

void UNuxPresentationHandle::SetColorScheme(ENuxColorSchemeMode ColorScheme)
{
  if (!bHasOutcome && Subsystem.IsValid()) Subsystem->SetSessionColorScheme(SessionId, ColorScheme);
}

void UNuxPresentationHandle::Dismiss(const FString& Reason)
{
  if (!bHasOutcome && Subsystem.IsValid()) Subsystem->DismissSession(SessionId, Reason);
}

void UNuxPresentationHandle::UpdateHandlers(
  const TArray<FNuxExternKey>& SendKeys,
  const TArray<FNuxExternKey>& SourceKeys,
  const TMap<FNuxExternKey, FNuxExternCallback>& CppSendHandlers,
  const TMap<FNuxExternKey, FNuxExternCallback>& CppSourceHandlers,
  UObject* ExternHandler,
  TOptional<bool> bUseDefaultAppAdapter,
  TOptional<ENuxStoreMode> StoreMode,
  UObject* StoreDelegate)
{
  if (!bHasOutcome && Subsystem.IsValid())
  {
    Subsystem->UpdateSessionHandlers(
      SessionId,
      SendKeys,
      SourceKeys,
      CppSendHandlers,
      CppSourceHandlers,
      ExternHandler,
      bUseDefaultAppAdapter,
      StoreMode,
      StoreDelegate);
  }
}
