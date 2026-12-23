#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Battle/BattleTypes.h"
#include "Battle/JRPGBattleVoices.h"
#include "JRPGBattleSceneSubsystem.generated.h"

class AJRPGBattleArena;
class AJRPGBattlePawn;
class UBattleSubsystem;
class USoundBase;
class UMaterialInterface;
class UJRPGBattleTransition;
class UJRPGBattleSplitView;
class UAudioComponent;
struct FStreamableHandle;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnJRPGBattleSceneEvent);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnJRPGBattleSceneAssembled, AJRPGBattleArena*, Arena, const TArray<AJRPGBattlePawn*>&, Pawns);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnJRPGFormationShifted, FVector, Translation, int32, Frames);

/**
 * A abertura da luta, depois da tela abrir e antes do primeiro prompt (Docs/Reference/BATTLE_RE_SWEEP.md seções 2.1 e 10.3, parte
 * 5.2): a varredura da câmera (o contador 0x80..0xC0 do FUN_80046A20) e os nomes dos inimigos com a linha de formação (o fluxo
 * 0x0A / 0x0B, 90 quadros, 120 com vantagem). As regras e o menu esperam as duas.
 */
UENUM(BlueprintType)
enum class EJRPGBattleIntroStage : uint8
{
	/** Sem abertura: a luta anda (ou nem começou). */
	None,
	/** A câmera sobe e se aproxima, depois fecha no centro (o caso 2). */
	Sweep,
	/** Os nomes dos inimigos e a linha de formação na tela. */
	Names
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnJRPGBattleIntroStage, EJRPGBattleIntroStage, Stage);

/**
 * A sequência de vitória (o sequenciador de resultados FUN_8004E568; Docs/Reference/BATTLE_RE_SWEEP.md seções 4.6 e 7.8, parte 6.1):
 * decidida a luta, a câmera para de frente para quem posa, e no quadro dos resultados ele toca a pose de vitória com a voz dele.
 */
UENUM(BlueprintType)
enum class EJRPGBattleVictoryStage : uint8
{
	/** A luta anda, não foi vitória, ou a arena desligou a sequência. */
	None,
	/** A espera antes da pose (a janela de carga do CD do original): a câmera no "stand-off" do caso 8, o herói ainda no idle. */
	StandOff,
	/** A pose de vitória toca (o hold dos resultados e o fade de saída): a câmera no braço "battle-over" do caso 6. */
	Pose
};

/**
 * UJRPGBattleSceneSubsystem
 * A ponte entre o UBattleSubsystem (que não conhece ator nenhum) e o mapa. Existe sozinho em todo
 * mapa jogado — não há nada para pôr na cena nem para configurar; quem é configurada é a arena.
 *
 * Começo de luta: escolhe a arena (AJRPGBattleArena::FindArenaFor no ponto do encontro; mapa sem
 * arena ganha uma provisória ali), escurece a tela (TransitionTime da arena) e, com ela TODA
 * preta, dispara OnFieldHidden (os inimigos do Field somem e voltam para casa) e manda a arena
 * montar a luta. Fim: escurece, a arena desmonta, OnFieldShown, a tela abre.
 *
 * Na luta (Fase 5) é também a ponte dos EVENTOS para os pawns: o ActionStart manda o pawn de quem age tocar a timeline
 * lógica (BeginAction), cada quadro lógico anda a reprodução (UpdatePlayback), e os fatos resolvidos (dano, miss,
 * bloqueio, queda, AP, Art) viram a reação do alvo e o texto em cima da cabeça. A luta fica segurada (HoldLogic)
 * enquanto a cena entra.
 *
 * Console (PIE): JRPG.Battle.Start <EnemyKey> [Quantos] [Level] e
 * JRPG.Battle.End [victory|defeat|escape|abort] (Docs/Guides/BATTLE_STAGE.md); para jogar sem HUD (o HUD é da Fase 7):
 * JRPG.Battle.Attack [inimigo], JRPG.Battle.Arts <botões> [inimigo] e JRPG.Battle.Auto (Docs/Guides/BATTLE.md).
 */
UCLASS()
class JRPGFRAMEWORK_API UJRPGBattleSceneSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

	/** Tela preta no começo da luta: o Field está para sumir (os inimigos se escondem e resetam). */
	UPROPERTY(BlueprintAssignable, Category = "JRPG|Battle Scene")
	FOnJRPGBattleSceneEvent OnFieldHidden;

	/** A luta está montada na arena (ainda com a tela preta, abrindo em seguida). */
	UPROPERTY(BlueprintAssignable, Category = "JRPG|Battle Scene")
	FOnJRPGBattleSceneAssembled OnSceneAssembled;

	/** Tela preta no fim da luta: a cena foi desmontada e o Field volta a aparecer. */
	UPROPERTY(BlueprintAssignable, Category = "JRPG|Battle Scene")
	FOnJRPGBattleSceneEvent OnFieldShown;

	/**
	 * A formação foi recentrada (AJRPGBattleArena::bRecentreFormation): Translation é quanto o centro dela andou, em mundo
	 * (o alvo do golpe até o centro da arena); Frames 0 = de uma vez (como o original), > 0 = deslizando nesses quadros lógicos.
	 * É o gancho das câmeras de ação: o original soma o mesmo deslocamento no foco da câmera no mesmo quadro ("focus pair"),
	 * e por isso o reposicionamento não se vê. Uma câmera que segue isto fica parada em relação aos combatentes.
	 */
	UPROPERTY(BlueprintAssignable, Category = "JRPG|Battle Scene")
	FOnJRPGFormationShifted OnFormationShifted;

	/** A abertura mudou de fase (a varredura, os nomes, e None quando acaba: aí a luta anda e o menu pode abrir). */
	UPROPERTY(BlueprintAssignable, Category = "JRPG|Battle Scene")
	FOnJRPGBattleIntroStage OnIntroStageChanged;

	/** Em que fase da abertura a luta está (None fora dela). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Scene")
	EJRPGBattleIntroStage GetIntroStage() const { return IntroStage; }

	/** Segundos desde o começo da abertura (o relógio da varredura da câmera); 0 fora dela. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Scene")
	float GetIntroElapsedSeconds() const;

	/** Em que fase da sequência de vitória a luta está (None fora dela); fica em Pose até a cena desmontar. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Scene")
	EJRPGBattleVictoryStage GetVictoryStage() const { return VictoryStage; }

	/**
	 * Quem posa na vitória: o herói que fez a última ação (o que derrubou o último inimigo), de pé; senão um herói de pé sorteado;
	 * as lutas do Songi forçam o lugar (UJRPGBattleRules::VictoryPoseSeat). Nulo fora da sequência.
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Scene")
	AJRPGBattlePawn* GetVictoryPawn() const { return VictoryPawn.Get(); }

	/** A coluna da pose sorteada (UJRPGBattleRules::VictoryPoseColumn: 0-1 saudável, 2-3 alternativa, 4-5 fraca). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Scene")
	int32 GetVictoryPoseColumn() const { return VictoryPoseColumn; }

	/**
	 * As vistas da pose (fase Pose): uma por coluna da tela dividida (AJRPGBattleArena::bVictorySplitScreen), da esquerda para a
	 * direita; sem divisão, uma só (quem posa). 0 fora da fase Pose. A vista 0 é a câmera da luta, as outras as do UJRPGBattleSplitView.
	 */
	int32 GetVictoryViewCount() const { return VictoryStage == EJRPGBattleVictoryStage::Pose ? VictoryViews.Num() : 0; }
	/** O herói da vista View (nulo fora). */
	AJRPGBattlePawn* GetVictoryViewPawn(int32 View) const;
	/** A coluna da pose (UJRPGBattleRules::VictoryPoseColumn) do herói da vista View. */
	int32 GetVictoryViewPoseColumn(int32 View) const { return VictoryViews.IsValidIndex(View) ? VictoryViews[View].PoseColumn : 0; }
	/** A tela dividida da vitória (nula até a primeira; GetViewCount 1 fechada). */
	UJRPGBattleSplitView* GetSplitView() const { return SplitView; }

	/** A arena da luta atual (pode ser a provisória); nula fora de luta. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Scene")
	AJRPGBattleArena* GetArena() const;

	/** O Field está escondido pela luta (entre OnFieldHidden e OnFieldShown). */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Scene")
	bool IsFieldHidden() const { return bFieldHidden; }

	/**
	 * Esconde o prompt de debug na tela ("Round 1 - command for Vahn: JRPG.Battle.Attack...") e o aviso vermelho de comando recusado
	 * enquanto a UI de comando da luta (UJRPGBattleUISubsystem) está de pé; as duas linhas continuam no log. Os comandos de console seguem
	 * valendo — é só a tela que fica limpa.
	 */
	void SetDebugPromptSuppressed(bool bSuppress);

	/**
	 * Carrega em segundo plano o que uma luta com estes heróis e inimigos usa (malhas, clips, Arts, vozes, sons e receitas de VFX) e
	 * segura na memória até a próxima chamada. Sem isto cada clip, voz e efeito era lido do disco no quadro em que tocava, e o jogo
	 * parava. A luta chama sozinha ao começar e espera o resto com a tela toda na cor da transição; quem souber antes (o cartão do
	 * round) chama antes, e não sobra espera.
	 */
	void PreloadFight(const TArray<FName>& Heroes, const TArray<FName>& Enemies);

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	enum class EPhase : uint8
	{
		Idle,
		/** Escurecendo para começar; a cena ainda não existe. */
		Entering,
		Assembled,
		/** Escurecendo para sair; a cena ainda está lá. */
		Leaving
	};

	UFUNCTION()
	void HandleBattleStarted(const FJRPGBattleSetup& Setup, const TArray<FJRPGCombatant>& Combatants);

	UFUNCTION()
	void HandleBattleEnded(EJRPGBattleResult Result);

	/** Um fato da resolução: o pawn certo toca a reação e mostra o texto. */
	UFUNCTION()
	void HandleBattleEvent(const FJRPGBattleEvent& Event);

	/** Quem digita / age mudou: avisa na tela de quem é o comando. */
	UFUNCTION()
	void HandleSlotChanged(int32 Slot, EJRPGBattleStage Stage);

	/** Um comando foi recusado: o motivo na tela, em vermelho, ao lado do prompt (a luta não parece travada). */
	UFUNCTION()
	void HandleCommandRefused(int32 Slot, const FString& Why);

	/** O prompt de quem digita, na tela e no log. */
	void ShowCommandPrompt(const UBattleSubsystem& Battle, int32 Slot) const;

	/** O Field voltou ao jogador: começa a carência de depois da luta no UBattleSubsystem. */
	void NoteFieldReturnedToBattleSubsystem();

	/** A cópia da timeline com o StartFrame no relógio de apresentação (o dos pawns): soma o UBattleSubsystem::GetPresentationOffset. */
	static FJRPGActionTimeline ToPresentationTimeline(const UBattleSubsystem& Battle, const FJRPGActionTimeline& Timeline);

	/** Um quadro lógico andou (o relógio de apresentação, UBattleSubsystem::GetPresentationFrame): os pawns tocam em compasso. */
	UFUNCTION()
	void HandleLogicFrame(int32 Frame);

	/**
	 * Planeja o recentrar da formação (ver AJRPGBattleArena::bRecentreFormation): Focus no centro da arena, ou o centro de todos
	 * quando nulo; comprime o que passa do limite. Desliza a partir do quadro Frame; um recentrar pela metade termina na hora.
	 */
	void PlanFormationShift(const AJRPGBattlePawn* Focus, int32 Frame);
	/** Anda o deslize do recentrar e a separação, um quadro (antes dos pawns tocarem o quadro deles). */
	void StepFormation(int32 Frame);
	/**
	 * Mede a aproximação da ação que Actor começou (o ângulo entre as frentes e os quadros da caminhada) e a manda às regras, se
	 * esta máquina é a autoridade (UBattleSubsystem::bApproachAuthority). Só para ação de golpe com alvo.
	 */
	static void SubmitApproachFor(UBattleSubsystem& Battle, const AJRPGBattlePawn& Actor, const AJRPGBattlePawn* Target,
		const FJRPGActionTimeline& Timeline);
	/** Anda o recentrar em curso pela fração dada (0..1) do total de cada um; o destino de quem caminha anda com o alvo dele. */
	void ApplyFormationShift(float Fraction);

	/** Põe a dilatação do tempo do mundo do slow das Arts (1 = normal); só mexe quando muda. */
	void SetShoutDilation(float Dilation);
	float ShoutDilation = 1.0f;
	/** A janela do slow em curso (tempo real). */
	double ShoutUntilRealTime = 0.0;

	/**
	 * Os commits do herói que age (o passo que ele começou): o grito, a fanfarra e a janela do slow saem daqui. Anda os passos da
	 * timeline das regras do último visto (VoiceActionIndex / VoiceStepIndex) até o que toca agora, nenhum pulado.
	 */
	void CommitActingSteps(const UBattleSubsystem& Battle, const AJRPGBattlePawn& Acting);
	int32 VoiceActionIndex = INDEX_NONE;
	int32 VoiceStepIndex = INDEX_NONE;

	/** O clarão do alvo do cursor (AJRPGBattleArena::TargetHighlightStrength), um quadro. */
	void UpdateTargetHighlight();

	/** O fantasma perto da câmera (AJRPGBattleArena::bCameraGhost), um quadro. */
	void UpdateCameraGhost(const UBattleSubsystem* Battle, const AJRPGBattlePawn* Acting);
	/** A opacidade de agora de cada pawn (anda até o alvo em CameraGhostFadeSeconds). */
	TMap<TWeakObjectPtr<AJRPGBattlePawn>, float> GhostOpacity;
	/** Até quando cada pawn segura o fantasma depois do teste o pegar (tempo real; AJRPGBattleArena::CameraGhostHoldSeconds). */
	TMap<TWeakObjectPtr<AJRPGBattlePawn>, double> GhostHoldUntil;
	/** O material do fantasma da arena da luta, carregado uma vez quando a cena abre (nulo = o dither). */
	UPROPERTY()
	TObjectPtr<UMaterialInterface> GhostMaterial;

	/** O canal de voz da luta (grito, fanfarra, grunhido do block). */
	UPROPERTY()
	FJRPGBattleVoices Voices;

	/**
	 * A música da luta no toque: escolhe a faixa, guarda a do Field e a corta (o som da transição toca sozinho). A faixa da luta
	 * entra AJRPGBattleArena::BattleMusicLeadSeconds antes de a tela terminar de abrir (ScheduleBattleMusic, agendada no toque), e
	 * não junto com o som da transição (bug 90).
	 */
	void StartBattleMusic(const FJRPGBattleSetup& Setup);
	/** A faixa escolhida no StartBattleMusic entra daqui a DelaySeconds (0 = agora), em corte seco. */
	void ScheduleBattleMusic(float DelaySeconds);
	void PlayPendingBattleMusic();
	/** Sai da luta: devolve a música do Field (e desiste da faixa da luta que ainda não tinha entrado). */
	void RestoreFieldMusic();
	UPROPERTY()
	TObjectPtr<USoundBase> FieldMusic;
	/** A faixa da luta esperando a tela abrir (nula depois que entra). */
	UPROPERTY()
	TObjectPtr<USoundBase> PendingBattleMusic;
	FTimerHandle BattleMusicTimer;
	bool bFieldMusicPersistent = false;
	/** A luta é dona da música (cortou a do Field): a saída a devolve. */
	bool bBattleMusicStarted = false;

	/** O make-way: os outros saem da linha entre Attacker e Target. */
	void MakeWay(const AJRPGBattlePawn* Attacker, const AJRPGBattlePawn* Target, int32 Frame);

	/** O recentrar em curso: quanto cada pawn anda no total, de que quadro, em quantos, e quanto já andou (0..1). */
	TMap<TWeakObjectPtr<AJRPGBattlePawn>, FVector> FormationShift;
	int32 FormationShiftStart = 0;
	int32 FormationShiftFrames = 1;
	float FormationShiftDone = 1.0f;

	/** Tela preta no começo: esconde o Field e monta. */
	void EnterBattleScene();
	/** Tela preta no fim: desmonta e mostra o Field. */
	void LeaveBattleScene();
	/** A vantagem de formação: o lado em desvantagem começa de costas (até agir ou apanhar). */
	void TurnAmbushedSideAway(AJRPGBattleArena& Current) const;

	/**
	 * A abertura: arma a varredura (ou nada, sem abertura na arena) antes de a cena avisar que está montada. DelaySeconds: a varredura
	 * espera tanto parada no primeiro quadro (a cor da transição ainda cobre a tela); RestartIntroClock a solta.
	 */
	void BeginIntro(float DelaySeconds = 0.0f);
	/** A varredura começa agora (a transição abriu): o relógio dela e o timer dos nomes contam daqui. */
	void RestartIntroClock();
	/** A varredura acabou: os nomes. */
	void EnterIntroNames();
	/** A abertura acabou: a ação que já começou entra no pawn e as regras andam. */
	void FinishIntro();
	/** Corta a abertura (a luta acabou no meio dela). */
	void CancelIntro();
	void SetIntroStage(EJRPGBattleIntroStage Stage);

	/**
	 * A sequência de vitória, um quadro lógico: na decisão escolhe quem posa e sorteia a pose (o tier pelo HP e pelas rodadas), e
	 * depois de UBattleSubsystem::VictoryLoadFrames manda o pawn tocar o clip. A câmera da luta lê a fase daqui.
	 */
	void UpdateVictory(const UBattleSubsystem& Battle, AJRPGBattleArena& Current);
	void ResetVictory();

	EJRPGBattleVictoryStage VictoryStage = EJRPGBattleVictoryStage::None;
	TWeakObjectPtr<AJRPGBattlePawn> VictoryPawn;
	int32 VictoryPoseColumn = 0;

	/** Uma vista da pose: o herói e a coluna da pose dele. */
	struct FVictoryView
	{
		TWeakObjectPtr<AJRPGBattlePawn> Pawn;
		int32 PoseColumn = 0;
	};
	/** As vistas da pose, da esquerda para a direita (GetVictoryViewCount). */
	TArray<FVictoryView> VictoryViews;
	/** Os heróis de pé na decisão, com a coluna da pose de cada um (a de quem posa é a VictoryPoseColumn). */
	TArray<FVictoryView> VictoryStanding;

	/** A entrada da pose: as vistas (uma por herói de pé, ou só quem posa), a tela dividida e as poses. */
	void EnterVictoryPose(AJRPGBattleArena& Current);

	/** A tela dividida da vitória (criada na primeira vez). */
	UPROPERTY()
	TObjectPtr<UJRPGBattleSplitView> SplitView;

	/**
	 * A tela de resultados (AJRPGBattleArena::bVictoryResults): paga a vitória (UBattleSubsystem::SettleVictory), segura a saída
	 * da luta, abre o input do WebUI (o "pular") e manda os cards para JRPGBattleHUD.results. Falso sem nada para mostrar.
	 */
	bool StartVictoryResults(AJRPGBattleArena& Current);
	/** A tela acabou (bSkip falso: depois da espera) ou o jogador pulou (bSkip: a luta sai já). Solta a saída da luta. */
	void FinishVictoryResults(bool bSkip);
	/** Os cards saem da tela e o input volta ao jogo, sem mexer na luta (a cena desmontando). */
	void HideVictoryResults();
	/** O JS da tela de resultados: 'results_done' (a contagem acabou) e 'results_skip' (o "pular"). */
	void HandleResultsInput(const FString& Action, int32 A, int32 B);
	bool bVictoryResultsUp = false;
	/** A tela abriu o input do WebUI (o menu da luta em BattleOpen) e tem de devolvê-lo. */
	bool bVictoryResultsInput = false;
	/** A espera depois da contagem, e a segurança de quando a tela não responde. */
	FTimerHandle VictoryResultsTimer;

	EJRPGBattleIntroStage IntroStage = EJRPGBattleIntroStage::None;
	double IntroStartTime = 0.0;
	FTimerHandle IntroTimer;

	void ChooseArena(const FJRPGBattleSetup& Setup);
	void ReleaseArena();
	float GetTransitionTime() const { return TransitionTime; }
	/** O fade da câmera para FadeColor (bToBlack) ou dela para a cena (com a tela dividida, todas as colunas). */
	void Fade(bool bToBlack);

	/**
	 * A transição do Field (passo 5b): resolve o estilo (o setup, a arena, a escolha do original) e começa a dos cinco estilos.
	 * Falso no Fade / Cut ou quando a captura falha (quem chama faz o fade de antes).
	 */
	bool StartFieldTransition(const FJRPGBattleSetup& Setup);
	/** A transição acabou com a tela toda branca (bWhite) ou preta: a luta monta e abre dessa cor. */
	void HandleTransitionFinished(bool bWhite);
	/** O estilo da transição desta luta (Auto resolvido): FJRPGBattleSetup, a arena, FUN_801CE8CC. */
	EJRPGBattleTransitionStyle ResolveTransitionStyle(const FJRPGBattleSetup& Setup, int32& OutSub) const;
	/** O som do começo da luta (o cue 0x1F, ou 0x4D numa luta de script), no primeiro quadro da transição. */
	void PlayTransitionSound(const FJRPGBattleSetup& Setup);
	/** A luta apareceu: o som do começo abaixa até sumir (AJRPGBattleArena::TransitionSoundFadeSeconds). */
	void FadeTransitionSound();
	/** A cor da transição começou a abrir sobre a luta: a abertura (a varredura) e o som. */
	void HandleTransitionReveal();

	UPROPERTY()
	TObjectPtr<UAudioComponent> TransitionSoundComponent;

	UPROPERTY()
	TObjectPtr<UJRPGBattleTransition> Transition;

	/** A cor do fade da câmera de agora: TransitionColor, ou a cor em que a transição terminou (a entrada abre dela). */
	FLinearColor FadeColor = FLinearColor::Black;
	/** A entrada desta luta foi pela transição (não pelo fade da câmera). */
	bool bEnteredByTransition = false;
	/** A luta abre por um fade da câmera (falso no corte seco). */
	bool bEntryFadeIn = true;

	TWeakObjectPtr<AJRPGBattleArena> Arena;
	/** A arena foi criada aqui (mapa sem arena) e morre com a luta. */
	bool bOwnsArena = false;
	bool bFieldHidden = false;

	/** O fade da arena da luta, guardado: a provisória morre antes da tela abrir no fim. */
	float TransitionTime = 0.35f;
	FLinearColor TransitionColor = FLinearColor::Black;

	FJRPGBattleSetup PendingSetup;
	TArray<FJRPGCombatant> PendingCombatants;

	EPhase Phase = EPhase::Idle;
	FTimerHandle TransitionTimer;

	/** O que o PreloadFight carregou: enquanto existir, nada disso sai da memória. */
	TSharedPtr<FStreamableHandle> FightAssets;

	/** A UI de comando está de pé: o prompt de debug na tela fica escondido (ver SetDebugPromptSuppressed). */
	bool bDebugPromptSuppressed = false;
};
