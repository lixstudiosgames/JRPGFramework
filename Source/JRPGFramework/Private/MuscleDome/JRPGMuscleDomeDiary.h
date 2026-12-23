#pragma once

#include "CoreMinimal.h"

/**
 * O diário do Muscle Dome: o que o modo fez nesta sessão, para ir junto quando o jogador manda um bug. Existe porque a build
 * Shipping não tem log (o UE_LOG some na compilação). Só entra o que o modo escreve aqui (MD_LOG e os eventos das lutas).
 * Fica também em Saved/MuscleDome/diary.txt: se o jogo fechar sozinho, a próxima sessão ainda tem o que veio antes.
 * Só na game thread.
 */
class FJRPGMuscleDomeDiary
{
public:
	static FJRPGMuscleDomeDiary& Get();

	/** Começa a sessão e guarda o diário da anterior. */
	void Start(const FString& Version);
	void Add(const FString& Line);
	/** A sessão acabou direito (sem isto a próxima sabe que o jogo fechou sozinho). */
	void Finish();

	/** O diário comprimido (zlib) em base64, no tamanho que o servidor aceita: o fim é o que fica. Vazio se não deu. */
	FString MakeReport(const FString& PC) const;

private:
	static FString FilePath();

	FString Text;
	FString Previous;
};

/** Um UE_LOG que também vai para o diário. */
#define MD_LOG(Verbosity, Format, ...) \
	do \
	{ \
		UE_LOG(LogTemp, Verbosity, Format, ##__VA_ARGS__); \
		FJRPGMuscleDomeDiary::Get().Add(FString::Printf(TEXT("[") TEXT(#Verbosity) TEXT("] ") Format, ##__VA_ARGS__)); \
	} while (false)
