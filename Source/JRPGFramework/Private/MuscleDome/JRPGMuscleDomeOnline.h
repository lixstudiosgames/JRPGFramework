#pragma once

#include "CoreMinimal.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/** De onde e como o AJRPGMuscleDome fala com o servidor do ranking. */
struct FJRPGMuscleDomeOnlineConfig
{
	/** "https://muscledome.exemplo.com", sem a barra do fim. */
	FString Url;
	FString Version;
	/** A chave desta versão (64 dígitos hex): assina os pedidos e confere as respostas. */
	FString Key;
	/** A chave pública (Ed25519, 64 dígitos hex) de quem publica o balanceamento. */
	FString PackPublicKey;
	/** Quem é este PC para o servidor (MakePlayerId). É a senha dele: nunca vai para o log nem para a UI. */
	FString PlayerId;
};

/**
 * A conversa com o servidor do ranking do Muscle Dome (pedidos assinados, respostas conferidas). O contrato está no
 * README.md do servidor. Só na game thread.
 */
class FJRPGMuscleDomeOnline : public TSharedFromThis<FJRPGMuscleDomeOnline>
{
public:
	/** Status = o do HTTP, ou 0 sem conexão (ou com uma resposta que não é do nosso servidor). Body só com Status > 0. */
	using FReply = TFunction<void(int32 Status, const TSharedPtr<FJsonObject>& Body)>;

	/** Nulo se a configuração está vazia ou errada: o modo funciona sem servidor. */
	static TSharedPtr<FJRPGMuscleDomeOnline> Create(const FJRPGMuscleDomeOnlineConfig& Config);

	void Get(const FString& Path, const FString& Query, FReply Reply);
	void Post(const FString& Path, const FString& Json, FReply Reply);

	/**
	 * Um pacote de balanceamento (as ondas e os levels): devolve os cursos dele, ou nulo se a assinatura não é da chave de quem
	 * publica ou se ele não é para esta versão do jogo.
	 */
	TSharedPtr<FJsonObject> OpenPack(const FString& Data, const FString& Sign, int32& OutNumber) const;

	/**
	 * O mesmo PC dá sempre o mesmo id, mesmo apagando o save: sai do id da instalação do Windows, embaralhado com o segredo do projeto
	 * (o id do Windows nunca sai daqui). Fallback = um valor guardado no save, para quando o sistema não tem um id (ou é o Wine/Proton).
	 */
	static FString MakePlayerId(const FString& Secret, const FString& Fallback);

	/** A configuração do PC para a estatística, em JSON. Só com o consentimento do jogador. */
	static FString DescribePC(const FString& Language, int32 Quality);

private:
	void Send(const FString& Verb, const FString& Path, const FString& Query, const FString& Json, FReply Reply, bool bMayFixClock);

	FJRPGMuscleDomeOnlineConfig Config;
	TArray<uint8> Key;
	/** Quanto somar ao relógio do PC para dar o do servidor (o servidor recusa mais de 2 minutos de diferença). */
	int64 ClockOffset = 0;
};
