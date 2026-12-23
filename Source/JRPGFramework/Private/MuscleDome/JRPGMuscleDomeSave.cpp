#include "MuscleDome/JRPGMuscleDomeSave.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/SecureHash.h"

namespace
{
	// O sal do plugin. É público (está no repositório): a proteção de verdade vem do segredo do projeto, que entra junto
	const TCHAR* PluginSalt = TEXT("JRPGFramework.MuscleDome.Rank.v1:7f3c9a1e5d2b8046");

	// A chave do HMAC: o SHA-1 do sal com o segredo (os dois em UTF-8)
	void MakeKey(const FString& Secret, uint8 OutKey[FSHA1::DigestSize])
	{
		const FTCHARToUTF8 Utf8(*(FString(PluginSalt) + TEXT("|") + Secret));
		FSHA1::HashBuffer(Utf8.Get(), Utf8.Length(), OutKey);
	}

	// Os campos assinados, em texto fixo: a ordem e o formato não podem mudar sem trocar a versão (v2: + tempo e maior hit;
	// uma entrada v1 não passa mais). Os rounds do Infinity entram só quando há: as entradas dos cursos continuam valendo
	FString SignedText(const FJRPGMuscleDomeRank& Rank)
	{
		const FString Text = FString::Printf(TEXT("v2|%s|%s|%d|%lld|%s|%d|%d"), *Rank.Course.ToString().ToLower(), *Rank.Fighter.ToString().ToLower(),
			Rank.Points, Rank.Date.GetTicks(), *Rank.Id.ToString(EGuidFormats::Digits), Rank.TimeMs, Rank.MaxHit);
		return Rank.Rounds > 0 ? FString::Printf(TEXT("%s|r%d"), *Text, Rank.Rounds) : Text;
	}
}

FString UJRPGMuscleDomeSave::Sign(const FJRPGMuscleDomeRank& Rank, const FString& Secret)
{
	uint8 Key[FSHA1::DigestSize];
	MakeKey(Secret, Key);
	const FTCHARToUTF8 Data(*SignedText(Rank));
	uint8 Hash[FSHA1::DigestSize];
	FSHA1::HMACBuffer(Key, FSHA1::DigestSize, Data.Get(), Data.Length(), Hash);
	return BytesToHex(Hash, FSHA1::DigestSize);
}

bool UJRPGMuscleDomeSave::IsSigned(const FJRPGMuscleDomeRank& Rank, const FString& Secret)
{
	return !Rank.Signature.IsEmpty() && Rank.Signature.Equals(Sign(Rank, Secret), ESearchCase::IgnoreCase);
}

UJRPGMuscleDomeSave* UJRPGMuscleDomeSave::LoadOrCreate()
{
	if (UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		if (UJRPGMuscleDomeSave* Loaded = Cast<UJRPGMuscleDomeSave>(UGameplayStatics::LoadGameFromSlot(SlotName, 0)))
		{
			return Loaded;
		}
		UE_LOG(LogTemp, Warning, TEXT("MuscleDome: o slot '%s' não é um save do Muscle Dome (corrompido?) — começando um novo."), SlotName);
	}
	return Cast<UJRPGMuscleDomeSave>(UGameplayStatics::CreateSaveGameObject(UJRPGMuscleDomeSave::StaticClass()));
}

bool UJRPGMuscleDomeSave::Write()
{
	const bool bOk = UGameplayStatics::SaveGameToSlot(this, SlotName, 0);
	if (!bOk)
	{
		UE_LOG(LogTemp, Error, TEXT("MuscleDome: falha ao gravar o slot '%s'."), SlotName);
	}
	return bOk;
}
