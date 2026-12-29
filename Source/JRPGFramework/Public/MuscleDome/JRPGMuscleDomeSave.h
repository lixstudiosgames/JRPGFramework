#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "JRPGMuscleDomeSave.generated.h"

/** Uma corrida completa no ranking (game over não entra). */
USTRUCT(BlueprintType)
struct JRPGFRAMEWORK_API FJRPGMuscleDomeRank
{
	GENERATED_BODY()

	/** A key do curso (FJRPGMuscleDomeCourse::Key). */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	FName Course;

	/** A key do lutador no DT_Characters. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	FName Fighter;

	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	int32 Points = 0;

	/** O tempo das lutas somadas, em milissegundos (do começo de cada luta ao fim dela; as telas entre rounds não contam). */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	int32 TimeMs = 0;

	/** A maior combo (o HIT) da corrida. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	int32 MaxHit = 0;

	/** Os rounds vencidos numa corrida do Infinity; 0 nos cursos (que só entram completos). */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	int32 Rounds = 0;

	/** Quando foi (UTC). */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	FDateTime Date;

	/** Único por corrida: a mesma entrada copiada duas vezes no arquivo conta uma vez só. */
	UPROPERTY(SaveGame, BlueprintReadOnly, Category = "JRPG|Muscle Dome")
	FGuid Id;

	/** HMAC-SHA1 (hex) dos campos acima. Mexeu em qualquer um, a entrada é descartada no load. */
	UPROPERTY(SaveGame)
	FString Signature;
};

/** Uma corrida que ainda não chegou ao ranking online (sem conexão): vai de novo quando o jogo abrir. */
USTRUCT()
struct FJRPGMuscleDomePendingRun
{
	GENERATED_BODY()

	/** O ticket que o servidor deu no começo da corrida (vale 7 dias). */
	UPROPERTY(SaveGame)
	FString Ticket;

	/** Vazio = o nome foi recusado: vai com o próximo nome que o servidor aceitar. */
	UPROPERTY(SaveGame)
	FString Name;

	/** Os rounds, já em JSON: repetir o mesmo pedido, byte a byte, nunca registra duas vezes. */
	UPROPERTY(SaveGame)
	FString Rounds;
};

/**
 * UJRPGMuscleDomeSave
 * O save do Muscle Dome, num slot só dele ("MuscleDome"): nunca toca nos slots da história (JRPGSave_N). Guarda o
 * ranking local, o idioma escolhido nas opções do modo e o que o ranking online precisa (o nome, a fila, o balanceamento baixado).
 *
 * O arquivo é binário (USaveGame) e cada entrada do ranking é assinada (Sign): editar os pontos, o curso ou o lutador
 * invalida a assinatura. A chave junta um sal do plugin com o segredo do projeto (AJRPGMuscleDome::RankingSecret), que
 * fica no mapa do jogo e não no código público. Não é à prova de quem desmonta o executável; é contra quem abre o arquivo
 * e troca um número.
 */
UCLASS()
class JRPGFRAMEWORK_API UJRPGMuscleDomeSave : public USaveGame
{
	GENERATED_BODY()

public:
	static constexpr const TCHAR* SlotName = TEXT("MuscleDome");

	/** 2: as entradas têm TimeMs e MaxHit (e a assinatura v2 cobre os dois). */
	UPROPERTY(SaveGame)
	int32 Version = 2;

	/** O código do idioma ('en', 'pt'...); vazio = o padrão da UI. */
	UPROPERTY(SaveGame)
	FString Language;

	UPROPERTY(SaveGame)
	TArray<FJRPGMuscleDomeRank> Ranks;

	/** O que o jogador aceitou: -1 = ainda não perguntamos, 0 = recusou, 2 = aceitou (1 = só o ranking, das primeiras builds de teste). */
	UPROPERTY(SaveGame)
	int32 OnlineMode = -1;

	/** Qual texto dos termos ele respondeu (AJRPGMuscleDome: TermsVersion). Um texto novo pergunta de novo. */
	UPROPERTY(SaveGame)
	int32 TermsAnswered = 0;

	/** O último nome que o servidor aceitou. */
	UPROPERTY(SaveGame)
	FString PlayerName;

	/** O id deste PC quando o sistema não tem um (FJRPGMuscleDomeOnline::MakePlayerId). */
	UPROPERTY(SaveGame)
	FString PlayerSeed;

	/** O último balanceamento baixado, com a assinatura (conferida de novo a cada vez): vale também sem conexão. */
	UPROPERTY(SaveGame)
	FString PackData;
	UPROPERTY(SaveGame)
	FString PackSign;

	UPROPERTY(SaveGame)
	TArray<FJRPGMuscleDomePendingRun> Pending;

	/** A assinatura de uma entrada com esse segredo (o do projeto; vazio também assina, só que fraco). */
	static FString Sign(const FJRPGMuscleDomeRank& Rank, const FString& Secret);

	/** A assinatura bate com os campos. */
	static bool IsSigned(const FJRPGMuscleDomeRank& Rank, const FString& Secret);

	/** O save do disco, ou um novo se não há (ou se o arquivo não é um save do Muscle Dome). */
	static UJRPGMuscleDomeSave* LoadOrCreate();

	/** Grava no slot. False se o disco recusou. */
	bool Write();
};
