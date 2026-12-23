#include "MuscleDome/JRPGMuscleDomeOnline.h"
#include "MuscleDome/JRPGMuscleDomeDiary.h"
#include "Dom/JsonObject.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformMisc.h"
#include "HttpModule.h"
#include "Interfaces/IHttpRequest.h"
#include "Interfaces/IHttpResponse.h"
#include "Misc/Base64.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "RHI.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UnrealEngine.h"

#if PLATFORM_WINDOWS
#include "Windows/WindowsHWrapper.h"
#include "Windows/AllowWindowsPlatformTypes.h"
#endif
// O OpenSSL tem um tipo UI, que bate com o namespace UI do UE
#define UI UI_ST
THIRD_PARTY_INCLUDES_START
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/rand.h>
#include <openssl/sha.h>
THIRD_PARTY_INCLUDES_END
#undef UI
#if PLATFORM_WINDOWS
#include "Windows/HideWindowsPlatformTypes.h"
#endif

namespace
{
	constexpr float TimeoutSeconds = 6.0f;

	/** Windows de mentira: o jogo rodando no Linux (Proton, Steam Deck) ou no Mac pelo Wine. */
	bool IsWine()
	{
#if PLATFORM_WINDOWS
		return FPlatformMisc::IsWine();
#else
		return false;
#endif
	}

	FString Hex(const uint8* Bytes, int32 Num)
	{
		return BytesToHexLower(Bytes, Num);
	}

	bool ParseHex(const FString& Text, int32 NumBytes, TArray<uint8>& Out)
	{
		if (Text.Len() != NumBytes * 2)
		{
			return false;
		}
		for (const TCHAR C : Text)
		{
			if (!FChar::IsHexDigit(C))
			{
				return false;
			}
		}
		Out.SetNumZeroed(NumBytes);
		return HexToBytes(Text, Out.GetData()) == NumBytes;
	}

	FString Sha256(const uint8* Data, int32 Num)
	{
		uint8 Hash[SHA256_DIGEST_LENGTH];
		SHA256(Data, Num, Hash);
		return Hex(Hash, SHA256_DIGEST_LENGTH);
	}

	FString Sign(const TArray<uint8>& Key, const FString& Text)
	{
		const FTCHARToUTF8 Utf8(*Text);
		uint8 Hash[EVP_MAX_MD_SIZE];
		unsigned int Length = 0;
		HMAC(EVP_sha256(), Key.GetData(), Key.Num(), reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length(), Hash, &Length);
		return Hex(Hash, static_cast<int32>(Length));
	}

	bool IsSignedBy(const TArray<uint8>& PublicKey, const TArray<uint8>& Signature, const FTCHARToUTF8& Message)
	{
		EVP_PKEY* Public = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, PublicKey.GetData(), PublicKey.Num());
		EVP_MD_CTX* Context = EVP_MD_CTX_new();
		const bool bOk = Public && Context && EVP_DigestVerifyInit(Context, nullptr, nullptr, nullptr, Public) == 1
			&& EVP_DigestVerify(Context, Signature.GetData(), Signature.Num(), reinterpret_cast<const uint8*>(Message.Get()), Message.Length()) == 1;
		EVP_MD_CTX_free(Context);
		EVP_PKEY_free(Public);
		return bOk;
	}
}

TSharedPtr<FJRPGMuscleDomeOnline> FJRPGMuscleDomeOnline::Create(const FJRPGMuscleDomeOnlineConfig& InConfig)
{
	if (InConfig.Url.IsEmpty())
	{
		return nullptr;
	}
	TSharedPtr<FJRPGMuscleDomeOnline> Online = MakeShared<FJRPGMuscleDomeOnline>();
	TArray<uint8> Unused;
	// http só no próprio PC, para testar: fora dele o nome e o id iriam abertos pela rede
	const bool bUrl = InConfig.Url.StartsWith(TEXT("https://")) || InConfig.Url.StartsWith(TEXT("http://127.0.0.1:"));
	if (!bUrl || InConfig.Version.IsEmpty() || !ParseHex(InConfig.Key, 32, Online->Key) || !ParseHex(InConfig.PackPublicKey, 32, Unused)
		|| !ParseHex(InConfig.PlayerId, 16, Unused))
	{
		MD_LOG(Error, TEXT("MuscleDome: online desligado — confira OnlineUrl (https), OnlineVersion, OnlineKey e PackPublicKey (64 dígitos hex) no ator."));
		return nullptr;
	}
	Online->Config = InConfig;
	Online->Config.Url.RemoveFromEnd(TEXT("/"));
	return Online;
}

void FJRPGMuscleDomeOnline::Get(const FString& Path, const FString& Query, FReply Reply)
{
	Send(TEXT("GET"), Path, Query, FString(), MoveTemp(Reply), true);
}

void FJRPGMuscleDomeOnline::Post(const FString& Path, const FString& Json, FReply Reply)
{
	Send(TEXT("POST"), Path, FString(), Json, MoveTemp(Reply), true);
}

void FJRPGMuscleDomeOnline::Send(const FString& Verb, const FString& Path, const FString& Query, const FString& Json, FReply Reply, bool bMayFixClock)
{
	const FTCHARToUTF8 Utf8(*Json);
	TArray<uint8> Body(reinterpret_cast<const uint8*>(Utf8.Get()), Utf8.Length());
	uint8 Random[16];
	if (RAND_bytes(Random, sizeof(Random)) != 1)
	{
		Reply(0, nullptr);
		return;
	}
	const FString Nonce = Hex(Random, sizeof(Random));
	const FString Time = LexToString(FDateTime::UtcNow().ToUnixTimestamp() + ClockOffset);
	const FString Text = FString::Join(TArray<FString>{ TEXT("MD1"), Verb, Path, Query, Config.Version, Time, Nonce, Config.PlayerId, Sha256(Body.GetData(), Body.Num()) }, TEXT("\n"));

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetVerb(Verb);
	Request->SetURL(Config.Url + Path + (Query.IsEmpty() ? FString() : TEXT("?") + Query));
	Request->SetHeader(TEXT("X-MD-Version"), Config.Version);
	Request->SetHeader(TEXT("X-MD-Time"), Time);
	Request->SetHeader(TEXT("X-MD-Nonce"), Nonce);
	Request->SetHeader(TEXT("X-MD-Player"), Config.PlayerId);
	Request->SetHeader(TEXT("X-MD-Sign"), Sign(Key, Text));
	Request->SetTimeout(TimeoutSeconds);
	if (Body.Num() > 0)
	{
		Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
		Request->SetContent(MoveTemp(Body));
	}
	Request->OnProcessRequestComplete().BindLambda(
		[Weak = AsWeak(), Verb, Path, Query, Json, Nonce, Reply = MoveTemp(Reply), bMayFixClock](FHttpRequestPtr, FHttpResponsePtr Response, bool bOk) mutable
	{
		const TSharedPtr<FJRPGMuscleDomeOnline> Self = Weak.Pin();
		if (!Self)
		{
			return;   // o mapa fechou
		}
		if (!bOk || !Response.IsValid())
		{
			Reply(0, nullptr);
			return;
		}
		const int32 Status = Response->GetResponseCode();
		if (Status == 404)
		{
			// O servidor não explica: quase sempre é o relógio do PC errado. Acerta pela hora da resposta e tenta mais uma vez
			FDateTime ServerTime;
			if (bMayFixClock && FDateTime::ParseHttpDate(Response->GetHeader(TEXT("Date")), ServerTime))
			{
				const int64 Offset = ServerTime.ToUnixTimestamp() - FDateTime::UtcNow().ToUnixTimestamp();
				if (FMath::Abs(Offset - Self->ClockOffset) > 30)
				{
					Self->ClockOffset = Offset;
					Self->Send(Verb, Path, Query, Json, MoveTemp(Reply), false);
					return;
				}
			}
			Reply(0, nullptr);
			return;
		}
		// Só vale o que o servidor assinou para este pedido: uma página de erro no caminho não é resposta
		const TArray<uint8>& Content = Response->GetContent();
		const FString Expected = Sign(Self->Key, FString::Printf(TEXT("MD1R\n%s\n%d\n%s"), *Nonce, Status, *Sha256(Content.GetData(), Content.Num())));
		TSharedPtr<FJsonObject> Object;
		if (!Response->GetHeader(TEXT("X-MD-Sign")).Equals(Expected, ESearchCase::CaseSensitive)
			|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Response->GetContentAsString()), Object) || !Object.IsValid())
		{
			MD_LOG(Warning, TEXT("MuscleDome: resposta sem assinatura válida em %s (HTTP %d)."), *Path, Status);
			Reply(0, nullptr);
			return;
		}
		Reply(Status, Object);
	});
	Request->ProcessRequest();
}

TSharedPtr<FJsonObject> FJRPGMuscleDomeOnline::OpenPack(const FString& Data, const FString& SignText, int32& OutNumber) const
{
	TArray<uint8> Public, Signature;
	if (!ParseHex(Config.PackPublicKey, 32, Public) || !FBase64::Decode(SignText, Signature) || Signature.Num() != 64
		|| !IsSignedBy(Public, Signature, FTCHARToUTF8(*(TEXT("MDPACK1\n") + Data))))
	{
		MD_LOG(Warning, TEXT("MuscleDome: balanceamento recusado — a assinatura não é da chave de quem publica."));
		return nullptr;
	}
	TSharedPtr<FJsonObject> Root;
	const TArray<TSharedPtr<FJsonValue>>* Games = nullptr;
	const TSharedPtr<FJsonObject>* Courses = nullptr;
	if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Data), Root) || !Root.IsValid() || !Root->TryGetNumberField(TEXT("number"), OutNumber)
		|| OutNumber <= 0 || !Root->TryGetArrayField(TEXT("games"), Games) || !Root->TryGetObjectField(TEXT("courses"), Courses))
	{
		MD_LOG(Warning, TEXT("MuscleDome: balanceamento recusado — conteúdo inválido."));
		return nullptr;
	}
	const bool bForUs = Games->ContainsByPredicate([this](const TSharedPtr<FJsonValue>& Game)
	{
		FString Version;
		return Game.IsValid() && Game->TryGetString(Version) && Version == Config.Version;
	});
	return bForUs ? *Courses : nullptr;
}

FString FJRPGMuscleDomeOnline::MakePlayerId(const FString& Secret, const FString& Fallback)
{
	// No Wine o id é o do prefixo do jogo, que pode vir pronto de um modelo e se repetir entre PCs: vale o do save
	const FString Machine = IsWine() ? FString() : FPlatformMisc::GetOperatingSystemId();
	const FTCHARToUTF8 KeyText(*(TEXT("JRPGFramework.MuscleDome.Player.v1|") + Secret));
	const TArray<uint8> SecretKey(reinterpret_cast<const uint8*>(KeyText.Get()), KeyText.Length());
	return Sign(SecretKey, Machine.IsEmpty() ? TEXT("save|") + Fallback : TEXT("os|") + Machine.ToLower()).Left(32);
}

FString FJRPGMuscleDomeOnline::DescribePC(const FString& Language, int32 Quality)
{
	FString OS, OSSub;
	FPlatformMisc::GetOSVersions(OS, OSSub);
	FString Out;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
	Writer->WriteObjectStart();
	Writer->WriteValue(TEXT("os"), ((IsWine() ? TEXT("Linux/Proton - ") : TEXT("")) + OS + TEXT(" ") + OSSub).TrimStartAndEnd().Left(64));
	Writer->WriteValue(TEXT("cpu"), FPlatformMisc::GetCPUBrand().TrimStartAndEnd().Left(64));
	Writer->WriteValue(TEXT("gpu"), GRHIAdapterName.TrimStartAndEnd().Left(64));
	Writer->WriteValue(TEXT("res"), FString::Printf(TEXT("%dx%d"), GSystemResolution.ResX, GSystemResolution.ResY));
	Writer->WriteValue(TEXT("lang"), Language.Left(8));
	Writer->WriteValue(TEXT("cores"), FMath::Clamp(FPlatformMisc::NumberOfCores(), 0, 1024));
	Writer->WriteValue(TEXT("ram"), FMath::Clamp(static_cast<int32>(FPlatformMemory::GetPhysicalGBRam()), 0, 4096));
	Writer->WriteValue(TEXT("quality"), FMath::Clamp(Quality, -1, 4));
	Writer->WriteObjectEnd();
	Writer->Close();
	return Out;
}
