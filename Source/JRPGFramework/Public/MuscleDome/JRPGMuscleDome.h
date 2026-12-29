#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Battle/BattleTypes.h"
#include "Party/JRPGPartyTypes.h"
#include "MuscleDome/JRPGMuscleDomeSave.h"
#include "Scalability.h"
#include "JRPGMuscleDome.generated.h"

class AJRPGBattleArena;
class AJRPGBattleWaves;
class FJRPGMuscleDomeOnline;
class FJsonObject;
class UBillboardComponent;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class USoundBase;

UENUM(BlueprintType)
enum class EJRPGMuscleDomeCourseKind : uint8
{
	/** Curso comum: as estrelas na placa. */
	Plain,
	/** O curso dos chefes: a placa de aço em brasa (caveira). */
	Boss,
	/** O modo sem fim (a placa de diamante): inimigos sorteados do WavesFile, até perder. */
	Infinity
};

/** O par de turnos de cada round de um lutador (a mediana do jogador esperto no simulador: muscle_dome_sim.py --par). */
USTRUCT(BlueprintType)
struct JRPGFRAMEWORK_API FJRPGMuscleDomePar
{
	GENERATED_BODY()

	/** Um por round, na ordem; faltando, o par é 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TArray<int32> Turns;
};

/** O level de um lutador em cada round de um curso (muscle_dome_sim.py: COURSE_SETUP). */
USTRUCT(BlueprintType)
struct JRPGFRAMEWORK_API FJRPGMuscleDomeLevels
{
	GENERATED_BODY()

	/** Um por round, na ordem, e pode descer (um inimigo fraco no meio do curso); o último vale para os rounds que faltarem. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TArray<int32> Rounds;
};

/** Um curso do Muscle Dome: a placa, as lutas (o arquivo de ondas), a pontuação e o reforço de cada lutador. */
USTRUCT(BlueprintType)
struct JRPGFRAMEWORK_API FJRPGMuscleDomeCourse
{
	GENERATED_BODY()

	/** A key ('beginner'): o nome na placa vem do idioma (course_<key>) e o ranking guarda por ela. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	FName Key;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	EJRPGMuscleDomeCourseKind Kind = EJRPGMuscleDomeCourseKind::Plain;

	/** As estrelas da placa de um curso comum. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome", meta = (ClampMin = "0", ClampMax = "5"))
	int32 Stars = 1;

	/**
	 * As ondas, um inimigo por round (AJRPGBattleWaves::WavesFile: o do projeto, senão o do plugin). No Infinity, o arquivo do
	 * sorteio (md_infinity.json: as regras e o level justo de cada inimigo por lutador), que não é um arquivo de ondas.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	FString WavesFile;

	/** O peso do curso na pontuação: a base de cada round é RoundBase * round * isto (Iniciante 1, Experiente 2...). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 ScoreMultiplier = 1;

	/** O par de turnos de cada round, por lutador (key do DT_Characters). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score")
	TMap<FName, FJRPGMuscleDomePar> Par;

	/** O level de cada lutador em cada round (key do DT_Characters). Sem a linha, level 1 o curso todo. A UI não o mostra. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TMap<FName, FJRPGMuscleDomeLevels> RoundLevels;

	/** O reforço em % no HP, ATK, UDF, LDF e SPD de cada lutador (0 ou sem a linha = nenhum). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TMap<FName, int32> Bonus;

	/** Sobe os tetos de atributo durante o curso: HP 99999, os outros 9999 (a AGL fica em 280). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	bool bRaiseStatCaps = false;
};

/**
 * AJRPGMuscleDome
 * O modo Muscle Dome (Docs/MUSCLE_DOME.md): arraste para o mapa do modo. Abre o menu da WebUI (98_muscledome) e conduz
 * cada corrida: curso → lutador → cartão do round → luta → contagem → próximo round; no fim, o placar e de volta ao menu;
 * na derrota, game over e o menu. As lutas são de um AJRPGBattleWaves (o de Waves, ou um criado aqui).
 *
 * O lutador entra sozinho, no level de cada round do curso, com o reforço do curso, sem equipamento, com todas as Arts dele e o Ra-Seru
 * no level 1. A party da história é guardada no começo da corrida e volta no fim (e os tetos de level e atributo também).
 * As lutas não pagam nada (sem EXP, Gold ou tela de resultados): a contagem do Muscle Dome as substitui.
 *
 * O ranking e o idioma ficam no save próprio do modo (UJRPGMuscleDomeSave, slot "MuscleDome"), com cada entrada
 * assinada. Defina RankingSecret no mapa do jogo: é ele que impede alguém de reassinar um ranking editado.
 */
UCLASS(Blueprintable)
class JRPGFRAMEWORK_API AJRPGMuscleDome : public AActor
{
	GENERATED_BODY()

public:
	AJRPGMuscleDome();

#if WITH_EDITORONLY_DATA
	UPROPERTY()
	TObjectPtr<UBillboardComponent> EditorIcon;
#endif

	/** Os cursos, na ordem das placas. O padrão: Beginner, Expert, Master e Boss (os levels da parte 7) e o Infinity. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TArray<FJRPGMuscleDomeCourse> Courses;

	/** Os lutadores da escolha (keys do DT_Characters); a foto da UI é images/<key em minúsculas>.png. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TArray<FName> Fighters;

	/** O level do Ra-Seru do lutador (1 = o primeiro; o simulador da parte 7 balanceou com ele). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome", meta = (ClampMin = "0"))
	int32 RaSeruLevel = 1;

	/** Quem roda as lutas. Vazio = um AJRPGBattleWaves criado aqui, com a Arena e a música abaixo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TObjectPtr<AJRPGBattleWaves> Waves;

	/** A arena das lutas (só com Waves vazio). Vazia = a arena escolhida pela posição deste ator. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TObjectPtr<AJRPGBattleArena> Arena;

	/**
	 * A câmera do menu (a da parede). No fim de cada luta a arena devolve a vista ao personagem do campo; o dome a traz
	 * de volta para cá quando a cena da luta sai. Vazia = a vista que estava ativa quando a luta começou.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TObjectPtr<AActor> MenuCamera;

	/**
	 * A UI na parede: um ator com malha (um plano um pouco à frente da parede, de frente para a MenuCamera, na proporção
	 * WallAspect). Com a câmera da parede o shell sai da tela e vai para esta malha num material translúcido iluminado
	 * (WallMaterial): recebe a luz e a névoa da cena. Na luta volta para a tela. Vazio = a UI fica na tela.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Wall")
	TObjectPtr<AActor> WallScreen;

	/** O material da parede. Parâmetros: UITexture (a página), SourceAspect (da textura) e TargetAspect (WallAspect). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Wall")
	TSoftObjectPtr<UMaterialInterface> WallMaterial = TSoftObjectPtr<UMaterialInterface>(FSoftObjectPath(TEXT("/JRPGFramework/UI/Materials/M_UIWall.M_UIWall")));

	/** Largura / altura da malha da parede. O palco do Muscle Dome fica nessa proporção e o resto da página é cortado. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Wall", meta = (ClampMin = "0.5", ClampMax = "4.0"))
	float WallAspect = 16.0f / 9.0f;

	/** A música das lutas (só com Waves vazio): RowName no DT_BattleMusic. None = a automática. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	FName BattleMusic;

	/** A música do menu (em laço no próprio som): entra com as placas, depois do Welcome, e para no começo da primeira luta. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	TSoftObjectPtr<USoundBase> MenuMusic = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Legaia/sounds/OST/OST_Muscle_Dome.OST_Muscle_Dome")));

	/** Abre o menu sozinho ao dar play (com o "Welcome to the Muscle Dome!"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome")
	bool bOpenOnBeginPlay = true;

	/** Espera antes de abrir o menu ao dar play (o shell da WebUI carregando). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome", meta = (ClampMin = "0.0"))
	float OpenDelay = 0.5f;

	/**
	 * Reserva: a contagem (ou o game over) abre assim que a câmera volta para a parede (OnFieldShown); se esse aviso
	 * não chegar, abre este tanto depois do fim da luta.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome", meta = (ClampMin = "0.0"))
	float AfterFightDelay = 1.5f;

	/**
	 * O segredo do ranking: entra na chave que assina cada pontuação. Defina no mapa do jogo (fica no projeto, fora do
	 * repositório público do plugin) e não troque depois de lançar: trocar invalida os rankings já gravados.
	 */
	UPROPERTY(EditAnywhere, Category = "Muscle Dome|Ranking", meta = (PasswordField = true))
	FString RankingSecret;

	/**
	 * O servidor do ranking online ("https://muscledome.exemplo.com"). Vazio = sem online: nada é perguntado ao jogador e
	 * nenhuma conexão é feita. Dele vem também o balanceamento (as ondas e os levels) publicado depois do lançamento; sem conexão vale
	 * o último baixado, senão os Courses daqui.
	 */
	UPROPERTY(EditAnywhere, Category = "Muscle Dome|Online")
	FString OnlineUrl;

	/** A versão do jogo para o servidor (GAME_VERSIONS de lá) e no rodapé do menu. */
	UPROPERTY(EditAnywhere, Category = "Muscle Dome|Online")
	FString OnlineVersion = TEXT("1.0.0");

	/** A chave desta versão no servidor (64 dígitos hex). Defina no mapa do jogo, nunca no plugin. */
	UPROPERTY(EditAnywhere, Category = "Muscle Dome|Online", meta = (PasswordField = true))
	FString OnlineKey;

	/** A chave pública de quem publica o balanceamento (64 dígitos hex; a privada fica só no PC de quem publica). */
	UPROPERTY(EditAnywhere, Category = "Muscle Dome|Online")
	FString PackPublicKey;

	/** Liga o online também no editor (desligado: o play usa os Courses e as ondas daqui, e não suja o ranking). */
	UPROPERTY(EditAnywhere, Category = "Muscle Dome|Online")
	bool bOnlineInEditor = false;

	// A pontuação de cada round vencido (o espelho de Extras/muscle_dome_sim.py: score_round; mudou lá, muda aqui):
	// base = RoundBase * round * ScoreMultiplier do curso; pontos = base * (100 + velocidade + vida + sem dano + estilo + hits) / 100.
	// No fim do curso, + ClearBonus * ScoreMultiplier * % do HP que sobrou / 100.

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 RoundBase = 100;

	/** % com a luta em 0 turnos: 100% no par do round, 0 no dobro do par. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 SpeedBonus = 200;

	/** % com o HP cheio depois da luta (proporcional ao que sobrou). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 HealthBonus = 100;

	/** % por vencer sem levar dano. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 PerfectBonus = 50;

	/** % pela maior Art especial do round: Hyper, Super, Miracle. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 HyperBonus = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 SuperBonus = 20;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 MiracleBonus = 40;

	/** % com a maior combo do round (o HIT do ComboTotal) no HitCap do lutador; proporcional abaixo dele. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 HitBonus = 100;

	/** A maior combo de cada lutador (key do DT_Characters): a Noa encadeia mais golpes por turno. Faltando, 14. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score")
	TMap<FName, int32> HitCap;

	/** Pontos no fim do curso com o HP cheio (vezes o ScoreMultiplier). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Score", meta = (ClampMin = "0"))
	int32 ClearBonus = 1000;

	/** Quantas corridas o ranking guarda por curso (as de mais pontos). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Muscle Dome|Ranking", meta = (ClampMin = "1"))
	int32 MaxRanksPerCourse = 50;

	/** Abre o menu do Muscle Dome (as placas). Ignorado com uma corrida em andamento. */
	UFUNCTION(BlueprintCallable, Category = "JRPG|Muscle Dome")
	void OpenMenu(bool bWithIntro = true);

	/** Há uma corrida em andamento (do 'start' até voltar ao menu). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Muscle Dome")
	bool IsRunActive() const { return bRunActive; }

	/**
	 * Teste, só fora do Shipping: com o menu aberto no play, vence o curso inteiro sem lutar (turnos e HP sorteados) e abre a tela final
	 * com o nome e o envio de verdade. Não entra no ranking deste PC. O servidor de testes (tests/local.py) aceita; o de verdade recusa,
	 * porque as lutas não têm tempo. No console: JRPG.MuscleDome.Win [curso] [lutador].
	 */
	void SimulateWin(FName CourseKey, FName FighterKey);

	/** O SimulateWin do Beginner com o primeiro lutador, no play que estiver rodando. */
	UFUNCTION(CallInEditor, Category = "Muscle Dome|Debug", meta = (DisplayName = "Simular vitória"))
	void SimulateWinInPlay();

	/** O ranking válido (o que o save tinha, sem as entradas adulteradas, mais as corridas desta sessão). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Muscle Dome")
	TArray<FJRPGMuscleDomeRank> GetRanks() const;

	/**
	 * O teto teórico de pontos de um curso (cada round com todos os bônus): pontuação acima disso no save é descartada.
	 * AtLeastRounds: os rounds vencidos no Infinity (que não tem um número fixo); num curso, conta pelo menos este tanto.
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Muscle Dome")
	int32 GetCourseMaxPoints(FName CourseKey, int32 AtLeastRounds = 0) const;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EPhase : uint8 { Closed, Menu, Starting, RoundCard, Fighting, Tally, Result };

	void HandleUIAction(const FString& Action, const FString& A, const FString& B);
	UFUNCTION()
	void HandleBattleEnded(EJRPGBattleResult Result);
	/** A cena da luta saiu (tela preta): a vista volta para a câmera do menu. */
	UFUNCTION()
	void HandleFieldShown();
	/** Um round vencido: os pontos, o que vai para o servidor, o level do próximo e a recuperação. Deixa a contagem pronta (PendingTallyJS). */
	void WinRound(int32 Turns, double FightSeconds);
	/** Começa a carregar a luta deste round, com o cartão ainda na tela. */
	void PreloadRound() const;
	void FinishSimulatedRun();
	void ReturnToMenuCamera();
	/** Põe o shell na parede (true) ou de volta na tela. */
	void SetUIOnWall(bool bOnWall);
	/** Liga a textura da página no material (ela muda quando a view é recriada) e avisa o JS. */
	void RefreshWall();

	/** Um inimigo do sorteio do Infinity, com os números do lutador da corrida. */
	struct FInfinityFoe
	{
		FName Key;
		/** O level em que o lutador vence quase sempre, saindo com uns 70% do HP. */
		int32 Level = 1;
		/** O maior level em que a luta ainda não acaba em 1 turno. */
		int32 MaxLevel = 1;
		int32 Par = 1;
	};
	/** As regras do Infinity ("rules" do arquivo). Slack = o level do lutador em % do justo; cai SlackDrop por round até MinSlack. */
	struct FInfinityRules
	{
		int32 BossEvery = 5;
		int32 Slack = 115;
		int32 SlackDrop = 1;
		int32 MinSlack = 50;
		int32 Heal = 20;
		int32 BossHeal = 40;
		/** O round em que o sorteio chega aos inimigos de level LadderTop; Window = a distância aceita em volta do level do round. */
		int32 LadderRounds = 30;
		int32 LadderTop = 50;
		int32 Window = 4;
		int32 NoRepeat = 8;
	};
	/** Lê o JSON do Infinity para este lutador. */
	bool LoadInfinity(const FString& Json, FName Key, FString& OutError);
	/** Sorteia o próximo round do Infinity: mais uma onda, e o level e o par dele na RunCourse. */
	void AddInfinityRound();
	bool IsInfinityRun() const { return bRunActive && RunCourse.Kind == EJRPGMuscleDomeCourseKind::Infinity; }
	/** O fim por derrota: a chamada do game over. No Infinity a corrida vai para o ranking e a tela mostra até onde ela foi. */
	FString EndInDefeatJS();

	/** O que o servidor precisa saber de um round vencido para refazer os pontos. */
	struct FRoundFact
	{
		int32 Turns = 1;
		int32 HP = 0;
		int32 MaxHP = 0;
		int32 Combo = 0;
		int32 TimeMs = 0;
		const TCHAR* Style = TEXT("none");
	};

	// O online (JRPGMuscleDomeOnline.h). Tudo volta na hora sem servidor ou sem o consentimento
	void StartOnline();
	bool IsOnline() const { return Online.IsValid() && Save && Save->OnlineMode > 0; }
	/** Avisa que o jogo abriu (com a estatística, se ele aceitou), pega o balanceamento novo e manda a fila. Then roda no fim, com ou sem resposta. */
	void SayHello(TFunction<void()> Then = nullptr);
	/** Troca as ondas e os levels pelos do pacote. False (e nada muda) se a assinatura ou qualquer curso dele não serve. */
	bool ApplyPack(const FString& Data, const FString& Sign);
	/** O JSON das ondas de um curso: o do pacote, senão o arquivo. */
	bool LoadCourseJson(const FJRPGMuscleDomeCourse& Course, FString& OutJson) const;
	/** Abre a corrida no servidor antes da primeira luta e a começa; sem resposta, ela começa do mesmo jeito e fica só no ranking local. */
	void OpenRun(int32 InCourseIndex, int32 FighterIndex, bool bMayUpdate);
	void BeginRun(int32 InCourseIndex, int32 FighterIndex);
	/** O fim do JSON do placar: o teclado do nome, ou por que a corrida não vai para o online. */
	FString OnlineEndJS() const;
	void RegisterRun(const FString& Name);
	/** Manda uma corrida da fila. bShow = o jogador está na tela do nome, esperando. */
	void SendPending(const FString& Ticket, bool bShow);
	/** Manda as corridas da fila, uma de cada vez. */
	void SendNextPending();
	void SetOnlineMode(int32 Mode);
	void FetchRanks(const FString& Board);
	/** O formulário de feedback; no bug vai junto o diário (JRPGMuscleDomeDiary.h). Vale mesmo com o online recusado: foi ele quem pediu para enviar. */
	void SendFeedback(const FString& Kind, const FString& Text);
	/** O idioma escolhido, senão o do Windows ("pt", "en"...). A UI cai no inglês se não tem esse. */
	FString GetLanguage() const;
	/** A configuração do PC em JSON (FJRPGMuscleDomeOnline::DescribePC). */
	FString DescribePC() const;
	/** Chama o JS só com a seção já aberta (uma resposta que chega no meio da luta não pode abrir o menu). */
	void CallOpenMenu(const FString& JSCall);

	/** Uma opção que o jogador mudou: 'master' / 'music' / 'sfx' (0 a 100), 'quality' (0 a 3), 'display' ("1920x1080:modo"). */
	void ApplySetting(const FString& Name, const FString& Value);
	FString BuildSettingsJS() const;

	bool StartRun(int32 CourseIndex, int32 FighterIndex);
	bool BuildFighter(const FJRPGMuscleDomeCourse& Course, FName Fighter);
	/** Põe o lutador no level do round (e o reforço do curso), com a mesma % de HP e MP, o AP e as condições que ele tinha. */
	bool SetFighterForRound(const FJRPGMuscleDomeCourse& Course, FName Key, int32 InRound);
	void StartFight();
	/** Os pontos do round que acabou de ser vencido (Turns da luta, HP depois dela, o dano levado, a maior especial). */
	int32 ScoreRound(int32 Turns, int32 HP, int32 MaxHP, int32 Taken) const;
	/** O bônus % da maior Art especial que o lutador fez nesta luta (o log de eventos da luta) e o nome dela para o servidor. */
	int32 StyleBonusThisFight(const TCHAR** OutStyle = nullptr) const;
	/** A maior combo (golpes que acertaram numa ação) do lutador nesta luta. */
	int32 BestComboThisFight() const;
	void ShowTally();
	void NextRoundOrClear();
	void RecordRank();
	void EndRun();

	/** Chama JRPGMuscleDome.<JSCall>; se a UI ainda não pode abrir (a luta fechando), tenta de novo por alguns segundos. */
	void ShowScreen(const FString& JSCall);
	void RetryScreen();

	void LoadSave();
	void SaveLanguage(const FString& Code);
	AJRPGBattleWaves* GetWaves() const;
	int32 CountRounds(const FJRPGMuscleDomeCourse& Course) const;
	FString BuildOpenPayloadJS(bool bWithIntro) const;
	FString BuildCoursesJS() const;
	FString BuildRanksJS() const;
	const FJRPGMuscleDomeCourse* FindCourse(FName Key) const;
	bool IsKnownFighter(FName Key) const;

	UPROPERTY(Transient)
	TObjectPtr<UJRPGMuscleDomeSave> Save;

	/** O Waves criado aqui (com Waves vazio). */
	UPROPERTY(Transient)
	TObjectPtr<AJRPGBattleWaves> OwnWaves;

	/** Nulo sem OnlineUrl (ou no editor, sem bOnlineInEditor). */
	TSharedPtr<FJRPGMuscleDomeOnline> Online;
	/** O balanceamento em uso (0 = os Courses do ator) e as ondas dele, por curso. */
	int32 PackNumber = 0;
	TMap<FName, FString> PackWaves;
	/** O ticket da corrida em andamento, se o servidor a abriu; RunNote = por que não ('offline', 'update'). */
	FString RunTicket;
	FString RunNote;
	/** Os inimigos do Infinity que o servidor sorteou, um por round. */
	TArray<FName> RunEnemies;
	TArray<FRoundFact> RunFacts;
	bool bSendingPending = false;
	bool bSendingFeedback = false;
	/** A corrida é do SimulateWin. */
	bool bSimulating = false;
	FTimerHandle HelloTimer;

	EPhase Phase = EPhase::Closed;
	bool bRunActive = false;
	bool bCleared = false;
	int32 CourseIndex = -1;
	/** O curso da corrida em andamento (uma cópia: o Infinity vai acrescentando os levels e os pares). */
	FJRPGMuscleDomeCourse RunCourse;
	FInfinityRules InfinityRules;
	TArray<FInfinityFoe> InfinityEnemies;
	TArray<FInfinityFoe> InfinityBosses;
	/** A qualidade do editor antes de o jogador mudar a do jogo no PIE: volta no fim. */
	TOptional<Scalability::FQualityLevels> EditorQuality;
	FName Fighter;
	int32 Round = 0;
	int32 Rounds = 0;
	int32 Total = 0;
	/** O HP do lutador no começo da luta em andamento (o dano levado = isto - o HP no fim). */
	int32 HPBeforeFight = 0;
	/** O HP e o HP máximo no fim da última luta vencida (o bônus do fim do curso). */
	int32 LastFightHP = 0;
	int32 LastFightMaxHP = 0;
	/** O relógio do começo da luta em andamento e o tempo das lutas da corrida (o TimeMs do ranking). */
	double FightStartTime = 0.0;
	double RunFightSeconds = 0.0;
	/** A maior combo da corrida (o MaxHit do ranking). */
	int32 RunMaxHit = 0;

	/** A contagem do round vencido, montada no fim da luta e mostrada depois do AfterFightDelay. */
	FString PendingTallyJS;

	/** O que a corrida mexeu e volta no fim: a party da história, o teto de level e os tetos de atributo. */
	TArray<FJRPGPartyMember> SavedRoster;
	int32 SavedMaxLevel = 0;
	TMap<FName, int32> SavedStatCaps;

	FString PendingScreenJS;
	int32 ScreenRetries = 0;
	FTimerHandle ScreenTimer;
	FTimerHandle FightTimer;
	/** A cena da luta já saiu (OnFieldShown) desde o começo desta luta. */
	bool bFieldBack = false;
	FDelegateHandle UIActionHandle;
	/** A vista de antes da luta, quando MenuCamera está vazia. */
	TWeakObjectPtr<AActor> ViewBeforeFight;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> WallMID;
	bool bUIOnWall = false;
	bool bWallWarned = false;
	FTimerHandle WallTimer;
};
