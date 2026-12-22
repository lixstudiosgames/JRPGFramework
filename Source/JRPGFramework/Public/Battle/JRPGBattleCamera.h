#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "JRPGBattleCamera.generated.h"

class AJRPGBattleArena;
class AJRPGBattlePawn;

/**
 * Uma pose da câmera da luta nas grandezas do original (FUN_801D5854 monta três vetores e o tween anda até eles): um FOCO no
 * mundo, o giro em volta dele, a inclinação, e o TR (a translação no espaço da vista) já em cm.
 */
USTRUCT(BlueprintType)
struct JRPGFRAMEWORK_API FJRPGBattleCameraPose
{
	GENERATED_BODY()

	/** O ponto que a câmera enquadra (o look-at do original), em mundo. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera")
	FVector Focus = FVector::ZeroVector;

	/** Para onde a câmera olha no plano, em graus de mundo (o Yaw de um FRotator). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera")
	float Yaw = 0.0f;

	/** Graus; positivo olha para baixo (o pitch do original). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera")
	float Pitch = 0.0f;

	/**
	 * O TR do original em cm: X = desvio lateral do foco na tela (negativo = foco à esquerda), Y = quanto o olho fica acima
	 * (o foco aparece abaixo do centro da tela), Z = a distância do olho até o foco, ao longo da vista.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera")
	FVector Offset = FVector::ZeroVector;

	/**
	 * O giro só anda num sentido (o "unwrap" dos casos 7 e 8 do original: nunca o arco curto de volta), a menos que falte pouco
	 * (OneWaySlackDegrees) no sentido contrário.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera")
	bool bOneWayYaw = false;
};

/** A opção Battle Camera do original (Close / Normal / Far): não é distância, é o quanto as tomadas da ação se mexem. */
UENUM(BlueprintType)
enum class EJRPGBattleCameraOption : uint8
{
	/** Tudo: o close do caso 7 (pull-in), a queda e a re-mira do caso 8. */
	Close,
	/** O padrão: sem o pull-in e sem os ajustes do caso 8. */
	Normal,
	/** O mais calmo: sem o giro lento da ação, o caso 8 fica no giro em que está, sem a câmera própria das Arts. */
	Far
};

/** O enquadramento que a câmera da luta está seguindo agora (os casos de FUN_801D5854). */
UENUM(BlueprintType)
enum class EJRPGBattleShot : uint8
{
	/** Caso 9: a formação inteira, de longe, girando devagar (o prompt da rodada, a confirmação, entre as ações). */
	Far,
	/** Caso 0: o close do herói comandado (o menu dele e a entrada das Arts), de frente, um pouco de lado. */
	Member,
	/** Caso 1: o cursor de alvo num inimigo: por trás e acima do herói, olhando o inimigo. */
	TargetEnemy,
	/** Caso 6: quem age (a preparação, a caminhada, o Spirit), no chão, a uma distância pelo tamanho do monstro. */
	Action,
	/** Caso 7: os dois (o meio entre atacante e alvo) durante os golpes, girando para o outro lado sem voltar pelo arco curto. */
	TwoShot,
	/** Caso 8: o alvo, no fim da ação ou no knockdown dele (e a queda de quem morreu, com a opção Close). */
	OnTarget,
	/**
	 * A câmera própria de uma Art (FUN_801D71B8): por cima de 6 / 7 / 8, enquanto um herói toca uma Art (ou o dash do Super /
	 * Miracle) que tem um "braço" no original; cortes rápidos (1, 3 ou 6 quadros) por trechos do clip.
	 */
	Art,
	/**
	 * A abertura da luta (a varredura do FUN_80046A20, antes do tick da luta): de trás da party, a câmera sobe e se aproxima por
	 * EntryDrift, depois fecha no centro da arena (o caso 2) e fica lá com os nomes dos inimigos.
	 */
	Entry,
	/**
	 * A vitória (o sequenciador FUN_8004E568, UJRPGBattleSceneSubsystem::GetVictoryStage): primeiro o "stand-off" do caso 8 em quem
	 * posa (a espera antes da pose), depois o braço "battle-over" do caso 6, de frente para ele, movido pelo script de câmera da
	 * pose de vitória de cada herói enquanto ela toca.
	 */
	Victory
};

/**
 * AJRPGBattleCamera
 * A câmera da luta (Docs/Reference/BATTLE_RE_SWEEP.md seção 7): a arena a cria na montagem quando não há BattleCamera posta à mão
 * (AJRPGBattleArena::bUseBattleCamera). A CADA quadro ela escolhe o enquadramento pelo estado da luta, monta a pose dele com os
 * combatentes vivos e anda até ela com o ease-out do original: cada passo de 30 Hz cobre 1/ChaseSteps do que falta, re-armado todo
 * quadro, então a câmera persegue um alvo que anda e nunca para seca numa troca de estado.
 *
 * Unidades: os números do original estão em unidades do PS1; as translações da câmera estão na escala 4x da luta
 * (cm = TR / 4 * cm por unidade), e "prescale" = x 1.6 (o 0x800 do plano geral vira 3276).
 *
 * Um Blueprint filho (AJRPGBattleArena::BattleCameraClass) muda os números, ou sobrescreve BuildShotPose.
 */
UCLASS(Blueprintable)
class JRPGFRAMEWORK_API AJRPGBattleCamera : public ACameraActor
{
	GENERATED_BODY()

public:
	AJRPGBattleCamera(const FObjectInitializer& ObjectInitializer);

	virtual void Tick(float DeltaSeconds) override;

	/** A arena da luta: lê os combatentes dela, segue o recentrar da formação e já se põe na primeira pose (sem deslizar). */
	void InitForArena(AJRPGBattleArena* InArena);

	/** O enquadramento de agora. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Camera")
	EJRPGBattleShot GetShot() const { return Shot; }

	/** A pose em que a câmera está (já andada) e a pose que ela persegue. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Camera")
	FJRPGBattleCameraPose GetLivePose() const { return Live; }

	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "JRPG|Battle Camera")
	FJRPGBattleCameraPose GetTargetPose() const { return Target; }

	/** O slot que a tomada de agora enquadra (o herói do menu, quem age) e o alvo dela (o cursor, o golpe); INDEX_NONE se nenhum. */
	int32 GetShotSlot() const { return ShotSlot; }
	int32 GetShotTargetSlot() const { return ShotTargetSlot; }

	/** Vai direto para a pose alvo de agora, sem o ease-out (um corte). */
	UFUNCTION(BlueprintCallable, Category = "JRPG|Battle Camera")
	void SnapToTarget();

	// --- Lente ---------------------------------------------------------------------------------

	/**
	 * A lente do original (H = 256 numa tela de 320 x 240: 64 graus na horizontal em 4:3, uns 50 na vertical), com a vertical presa:
	 * uma tela mais larga mostra mais dos lados, nunca menos em cima e embaixo. Desligado, a câmera fica com a lente do componente.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Lens")
	bool bOriginalLens = true;

	/** Graus na horizontal numa tela 4:3 (o original: 64). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Lens", meta = (ClampMin = "10.0", ClampMax = "170.0", EditCondition = "bOriginalLens"))
	float FieldOfView43 = 64.0f;

	// --- O movimento ---------------------------------------------------------------------------

	/**
	 * O ease-out: cada passo de 30 Hz anda 1/ChaseSteps do que falta (o a3 = 0xC do original: 6 passos de 2 quadros). Maior = mais
	 * devagar. 0 = corte seco.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Motion", meta = (ClampMin = "0.0"))
	float ChaseSteps = 6.0f;

	/** O mesmo para o plano geral (o a3 = 0xE do caso 9: 7 passos). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Motion", meta = (ClampMin = "0.0"))
	float FarChaseSteps = 7.0f;

	/**
	 * Nosso: do plano geral (Begin, Escape, entre as ações) para o close do menu de um herói ou do cursor de alvo, e de um close do
	 * menu para outro (outro herói, o cursor em outro alvo), a câmera chega em tantos segundos (ease-out cúbico), em vez do ease-out
	 * do original, que leva quase um segundo. 0 = o do original.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Motion", meta = (ClampMin = "0.0"))
	float MenuEnterBlendSeconds = 0.3f;

	/**
	 * Multiplica toda distância do olho ao foco (o TR.z de todo enquadramento): 1 = a do original. Mais = mais longe (os modelos
	 * novos, uma tela grande).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Motion", meta = (ClampMin = "0.1"))
	float DistanceScale = 1.0f;

	/**
	 * Inverte o lado dos giros presos a um personagem (o original é Y para baixo, e o giro dele é "frente do personagem menos o
	 * ângulo"): o close do menu sai do outro lado do rosto, e o mesmo para os da ação.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Motion")
	bool bMirrorYaw = false;

	// --- Plano geral (caso 9) e órbita --------------------------------------------------------

	/**
	 * O giro do primeiro quadro, em graus (0 = de trás da party, olhando para os inimigos). O original abre em 0, com as duas
	 * fileiras uma atrás da outra na tela, e sai disso pela órbita; um pouco de lado já abre com as duas à vista.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Far")
	float StartYaw = 20.0f;

	/** A órbita do plano geral: o giro anda sozinho enquanto ninguém age (o original: -2 unidades por quadro, uns -10,5 graus/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Far")
	bool bOrbit = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Far", meta = (EditCondition = "bOrbit"))
	float OrbitDegreesPerSecond = -10.546875f;

	/** Inclinação do plano geral em unidades do original (4096 = 360 graus): 32 = 2,8 graus. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Far")
	float FarPitchUnits = 32.0f;

	/** O TR.y do plano geral (1280: o olho uns 139 cm acima do foco). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Far")
	float FarLiftUnits = 1280.0f;

	/** Distância = prescale(max(largura * FarSpanFactor, FarMinSpanUnits)): 1 contra 1 nos lugares de ±800 dá 7680 (uns 831 cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Far", meta = (ClampMin = "0.0"))
	float FarSpanFactor = 3.0f;

	/** O piso da distância do plano geral, antes do prescale (0x800: a formação encolhida quando o atacante chega no alvo). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Far", meta = (ClampMin = "0.0"))
	float FarMinSpanUnits = 2048.0f;

	// --- Abertura (a varredura de entrada, UJRPGBattleSceneSubsystem::GetIntroStage) ------------

	/** Usar a varredura do original na abertura. Desligado, a abertura fica no plano geral. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	bool bEntryShots = true;

	/** O giro da varredura, em graus a partir da arena (0 = de trás da party, olhando para os inimigos: o giro 0 do original). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	float EntryYawDegrees = 0.0f;

	/**
	 * A pose em que a varredura começa (a do init da luta, capturada: inclinação 60, TR (0, 1280, 7168), o Z já na escala da
	 * câmera) e quanto ela anda por vsync na subida (TR.y += 0x30, TR.z -= 0x40 por passo de 2 vsyncs, com o passo 2).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	float EntryStartPitchUnits = 60.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	float EntryStartLiftUnits = 1280.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry", meta = (ClampMin = "0.0"))
	float EntryStartDepthUnits = 7168.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	float EntryLiftPerFrame = 48.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	float EntryPullPerFrame = 64.0f;

	/** O caso 2 em que ela fecha: inclinação 0, TR (0, 0x600, prescale(0x700)), o foco no centro da arena, ease-out de 6 passos. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	float EntryPitchUnits = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry")
	float EntryLiftUnits = 1536.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Entry", meta = (ClampMin = "0.0"))
	float EntryDepthUnits = 1792.0f;

	// --- Menu (casos 0 e 1) ---------------------------------------------------------------------

	/**
	 * Usar os closes do menu (o herói comandado, o cursor de alvo). Desligado, o menu fica no plano geral. Precisa da UI de comando
	 * (UJRPGBattleUISubsystem); pelos comandos de console fica sempre no plano geral.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	bool bMenuShots = true;

	/** Caso 0: o giro em volta do herói, em unidades do original (0x8F0: de frente, 21 graus de lado). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	float MemberYawUnits = 2288.0f;

	/** Caso 0: inclinação (32 = 2,8 graus). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	float MemberPitchUnits = 32.0f;

	/** Caso 0: o desvio lateral (-0x200: o herói à esquerda da tela, o menu à direita). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	float MemberSideUnits = -512.0f;

	/** Caso 0: a distância, antes do prescale (0x600: uns 266 cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu", meta = (ClampMin = "0.0"))
	float MemberDepthUnits = 1536.0f;

	/**
	 * Caso 0: a altura do olho por herói (a tabela 0x801F4D2C do original, pela chave do combatente): Vahn 1152 (uns 125 cm),
	 * Noa 960, Gala 1408. Quem não está aqui usa MemberDefaultLiftUnits.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	TMap<FName, float> MemberLiftUnits;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	float MemberDefaultLiftUnits = 1152.0f;

	/** Caso 1: inclinação (0x100 = 22,5 graus, olhando de cima). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	float TargetPitchUnits = 256.0f;

	/** Caso 1: a altura do olho (0x600, uns 166 cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu")
	float TargetLiftUnits = 1536.0f;

	/** Caso 1: a distância, antes do prescale (0x800: uns 355 cm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Menu", meta = (ClampMin = "0.0"))
	float TargetDepthUnits = 2048.0f;

	// --- Ação (casos 6, 7 e 8) ---------------------------------------------------------------------

	/** Usar as tomadas da ação. Desligado, a ação fica no plano geral. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	bool bActionShots = true;

	/** A opção Battle Camera do original (o padrão dele é Normal). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	EJRPGBattleCameraOption CameraOption = EJRPGBattleCameraOption::Normal;

	/** O TR.y das tomadas da ação (0x500: o olho uns 139 cm acima do chão). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float ActionLiftUnits = 1280.0f;

	/**
	 * A distância da ação vem do tamanho do monstro (FUN_801F0348): clamp(classe << 7, ActionMinDepthUnits, ActionMaxDepthUnits),
	 * a classe do alvo quando um herói ataca, a do próprio monstro quando ele ataca. 0xC00 = uns 532 cm, 0x1400 = uns 887 cm.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action", meta = (ClampMin = "0.0"))
	float ActionMinDepthUnits = 3072.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action", meta = (ClampMin = "0.0"))
	float ActionMaxDepthUnits = 5120.0f;

	/**
	 * Nosso: a distância nos golpes e em quem apanha (casos 7 e 8) é a da ação vezes isto; 1 = a do original. A opção Close não o
	 * usa (ela já tem os 3/5 dela).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action", meta = (ClampMin = "0.1"))
	float StrikeDistanceScale = 0.8f;

	/** A distância do Spirit (0x800: o close do estado 0x46). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action", meta = (ClampMin = "0.0"))
	float SpiritDepthUnits = 2048.0f;

	/**
	 * Os quatro ângulos de cada ação (o byte ctx[+0xD], sorteado no começo dela): o bit 0 filma do outro lado (meia volta), o bit 1
	 * de baixo (a inclinação + StylePitchUnits e o olho em StyleLiftUnits). O herói que golpeia volta ao ângulo 0 no primeiro golpe.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	bool bRandomStyle = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float StylePitchUnits = 128.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float StyleLiftUnits = 1024.0f;

	/**
	 * O giro da ação (a escada ctx[+0x6DA], "ângulo - frente de quem age"): 0x800 no começo (de frente), 0x200 numa ação de golpe
	 * (três quartos por trás), e no primeiro golpe de um herói 0x280 ou 0xA80 (um dos dois lados, sorteado). Depois anda sozinho.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float SeedYawUnits = 2048.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float AttackYawUnits = 512.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float SwingYawUnits = 640.0f;

	/** O giro lento de toda ação (o original: + max(1, 4 * passo / 3) por passada, uns 60 por segundo, 5 graus/s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float DriftUnitsPerSecond = 60.0f;

	/** O que os casos 7 e 8 tiram do giro da ação (0x700: a câmera passa para o outro lado, pelo arco longo). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	float TwoShotYawUnits = 1792.0f;

	/** Folga do giro de um sentido só: menos que isto no sentido contrário anda pelo caminho curto (não dá a volta inteira). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action", meta = (ClampMin = "0.0", ClampMax = "180.0"))
	float OneWaySlackDegrees = 20.0f;

	/**
	 * A câmera própria das Arts (o override FUN_801D71B8): 13 "braços" por herói / Art (Vahn, Noa, Gala), cada um com trechos
	 * pelo cursor do clip, somando valores do DT_ArtCamera (Extras/generate_art_camera_csv.py) e rampas. A opção Far a desliga, e
	 * ela não roda com o alvo morto. Sem o DT_ArtCamera os braços rodam com as linhas em 0 (e um aviso no log).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Arts")
	bool bArtShots = true;

	/**
	 * O braço do dash do Super / Miracle (o clip 0x1A) escolhe o enquadramento pela contagem de loops do clip, que o original
	 * repete; o nosso toca uma vez, então a contagem sai do progresso: começa em StarterLoopCount e desce até 0 no fim do clip.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Arts", meta = (ClampMin = "1"))
	int32 StarterLoopCount = 5;

	/** O rate do disco do clip do dash (o das Arts vem do DT_ArtHits): o cursor do clip é segundos x 7,5 x rate keyframes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Arts", meta = (ClampMin = "1"))
	int32 StarterDiscRate = 2;

	/**
	 * Seguir a opção Battle Camera do jogo (a tela de opções, UBattleSubsystem::GetBattleCameraOption) em vez de CameraOption.
	 * Desligado, vale o CameraOption desta câmera.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action")
	bool bFollowGameOption = true;

	/** Quanto a tomada do fim da ação fica depois que ela acaba (o timer 0x3C do done band: 60 quadros). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Action", meta = (ClampMin = "0.0"))
	float DoneHoldSeconds = 1.0f;

	// --- Vitória (UJRPGBattleSceneSubsystem::GetVictoryStage) -------------------------------------

	/** Usar as tomadas da vitória. Desligado, o hold da vitória fica no plano geral. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Victory")
	bool bVictoryShots = true;

	/**
	 * A espera antes da pose (o "stand-off" do caso 8, 0x801D6B9C): inclinação 0, TR (0, VictoryStandOffLiftUnits, raio * 5 / 2) com
	 * o raio do corpo do herói (0x280 em todo membro da party), o giro pela escada da última ação.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Victory")
	float VictoryStandOffLiftUnits = 1024.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Victory", meta = (ClampMin = "0.0"))
	float VictoryBodyRadiusUnits = 640.0f;

	/**
	 * A pose (o braço "battle-over" do caso 6, 0x801D5CFC): de frente para o herói (0x800 - a frente dele), a distância crua
	 * VictoryDepthUnits (0x500), o olho a VictoryHeightScale vezes a altura do centro do corpo, com o piso VictoryFloorUnits (0x280;
	 * um quarto do que falta vira inclinação). O script de cada herói / pose soma a isto com o acumulador (8 por quadro de tela).
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Victory", meta = (ClampMin = "0.0"))
	float VictoryDepthUnits = 1280.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Victory")
	float VictoryHeightScale = 5.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Victory")
	float VictoryFloorUnits = 640.0f;

	/** Mostrar na tela o enquadramento e a pose (debug no PIE). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Battle Camera|Debug")
	bool bPrintDebug = false;

	/**
	 * O plano geral (caso 9) para estes pés, sem o giro: o foco (centro da caixa da formação no plano da arena, no chão médio), a
	 * inclinação e o TR em cm. A luta (BuildFarPose) e o preview da órbita na arena (AJRPGBattleArena::bPreviewCameraOrbit, pelo
	 * CDO da BattleCameraClass) usam esta mesma conta. False sem pés.
	 */
	bool ComputeFarFraming(const AJRPGBattleArena& ForArena, const TArray<FVector>& Feet, FJRPGBattleCameraPose& OutPose) const;

	/**
	 * Onde o olho fica em relação ao foco, para qualquer giro: a distância no plano (o raio da órbita) e a altura acima do foco.
	 * A mesma conta do ApplyLivePose.
	 */
	static void GetEyeRadiusAndHeight(const FJRPGBattleCameraPose& Pose, double& OutRadius, double& OutHeight);

protected:
	/**
	 * O enquadramento de agora (e de quem: o slot do personagem e o do alvo, INDEX_NONE quando não há) e a pose alvo dele,
	 * re-armada todo quadro como no original. Um filho em C++ pode trocar a escolha inteira.
	 */
	virtual EJRPGBattleShot ChooseShot(int32& OutSlot, int32& OutTargetSlot) const;
	virtual bool BuildShotPose(EJRPGBattleShot InShot, float DeltaSeconds, FJRPGBattleCameraPose& OutPose);

	/** Caso 9: a caixa da formação inteira; o giro é o da câmera (passa direto), a órbita anda ele. */
	bool BuildFarPose(float DeltaSeconds, FJRPGBattleCameraPose& OutPose);
	/** Caso 0: o close do herói ShotSlot. */
	bool BuildMemberPose(FJRPGBattleCameraPose& OutPose) const;
	/** Caso 1: do herói ShotSlot para o inimigo ShotTargetSlot. */
	bool BuildTargetEnemyPose(FJRPGBattleCameraPose& OutPose) const;
	/** Caso 6: quem age. */
	bool BuildActionPose(FJRPGBattleCameraPose& OutPose) const;
	/** Caso 7: o meio entre quem age e o alvo. */
	bool BuildTwoShotPose(FJRPGBattleCameraPose& OutPose) const;
	/** Caso 8: o alvo (o ramp da queda anda com DeltaSeconds). */
	bool BuildOnTargetPose(float DeltaSeconds, FJRPGBattleCameraPose& OutPose);
	/** A varredura da abertura: a subida (bEntryDrifting, a pose de uma vez) e depois o caso 2. */
	bool BuildEntryPose(FJRPGBattleCameraPose& OutPose);
	/** A vitória: o stand-off em quem posa e, com a pose tocando, o braço battle-over com o script da pose (zera rampa e acumulador no commit dela). */
	bool BuildVictoryPose(FJRPGBattleCameraPose& OutPose);
	/**
	 * O braço battle-over do caso 6 com a pose tocando, para um herói e a coluna da pose dele (a rampa e o acumulador são os desta
	 * câmera: todas as poses entram no mesmo quadro). A vista 0 e cada coluna da tela dividida usam este.
	 */
	bool BuildVictoryPoseFor(const AJRPGBattlePawn* Poser, int32 PoseColumn, FJRPGBattleCameraPose& OutPose) const;
	/** As colunas 1..N-1 da tela dividida da vitória (UJRPGBattleSplitView): cada câmera extra na pose do herói dela, com o mesmo ease-out. */
	void UpdateSplitViews(float DeltaSeconds, float Steps);

	/**
	 * A câmera própria da Art que toca (o override do original): monta a pose do braço dela e devolve os passos do ease-out dele
	 * (a duração do original / 2). Falso sem braço (a tomada da ação fica).
	 */
	bool BuildArtPose(FJRPGBattleCameraPose& OutPose, float& OutSteps);
	/**
	 * Um braço do original sobre a pose crua (pitch / giro / roll em unidades, TR x / y / z na escala da câmera, z cru): Character
	 * 1 Vahn, 2 Noa, 3 Gala; ArtId o clip latched (0x1A dash, 0x1B..0x32 Arts); Select a contagem de loops; Cursor o cursor do
	 * clip em 1/16 de keyframe. Falso sem braço.
	 */
	bool RunArtArm(int32 Character, int32 ArtId, int32 Select, int32 Cursor, int32 (&Rot)[3], int32 (&Dist)[3], int32& OutDuration);
	/** O valor de uma linha do DT_ArtCamera na coluna dada (0 sem a tabela). */
	int32 ArtTrack(int32 Row, int32 Column) const;
	void LoadArtTracks();

	/** A ação de agora: quem age, o começo de uma ação nova (o sorteio do ângulo, a escada, a distância), o primeiro golpe, o fim. */
	void UpdateActionState(float DeltaSeconds);
	/** O giro da ação (escada + ângulo sorteado + Extra), preso à frente de quem age. */
	float ActionYaw(const AJRPGBattlePawn* Actor, float ExtraUnits) const;
	/** O TR e a inclinação base da ação (o ângulo de baixo do bit 1). */
	void ApplyActionBase(FJRPGBattleCameraPose& OutPose) const;

	/**
	 * O giro do original preso à frente de um personagem ("ângulo - frente do personagem", em unidades) como o Yaw de mundo da
	 * câmera: o ângulo é medido a partir de olhar para o rosto dele (0x800 = de frente, 0 = por trás), bMirrorYaw troca o lado.
	 */
	float FacingRelativeYaw(const AJRPGBattlePawn* Pawn, float Units) const;

	/** O pawn de um slot (nulo se não há ou não está à vista). */
	AJRPGBattlePawn* PawnForSlot(int32 Slot) const;

	/** Unidades do original (4096 = 360 graus) para graus. */
	static float UnitsToDegrees(float Units) { return Units * (360.0f / 4096.0f); }
	/** Uma translação da câmera (escala 4x da luta) em cm. */
	float CameraUnitsToCm(float Units) const;
	/** O prescale do original: x 1.6 (uma profundidade crua para a escala da câmera). */
	static float Prescale(float Units) { return Units * 1.6f; }

	/** Os combatentes à vista (vivos e caídos que ainda aparecem). */
	TArray<AJRPGBattlePawn*> GetVisiblePawns() const;
	/** Onde estão os pés do pawn (o ator está no meio da cápsula). */
	static FVector FeetOf(const AJRPGBattlePawn* Pawn);

private:
	/** A formação andou (o recentrar): o foco anda junto no mesmo quadro, como o "focus pair" do original, e ninguém vê o salto. */
	UFUNCTION()
	void HandleFormationShifted(FVector Translation, int32 Frames);

	/**
	 * Anda Live até Target com o ease-out (Steps = os passos de 30 Hz; 0 = corte). bShotChanged: o golpe acabou de começar (a tomada
	 * de quem age virou 7 / 8): é quando um giro de sentido único escolhe o arco longo; depois ele segue pelo caminho curto quando
	 * chega a menos de meia volta. As outras trocas (da câmera da Art de volta, 7 <-> 8) vão pelo caminho curto.
	 */
	void Chase(float DeltaSeconds, float Steps, bool bShotChanged, float AlphaOverride = -1.0f);
	/** Põe o ator na pose Live. */
	void ApplyLivePose();
	/** Onde fica o olho e para onde ele olha numa pose (o ApplyLivePose e as câmeras da tela dividida). */
	static FTransform PoseToTransform(const FJRPGBattleCameraPose& Pose);
	void ApplyLens();

	TWeakObjectPtr<AJRPGBattleArena> Arena;
	FJRPGBattleCameraPose Live;
	FJRPGBattleCameraPose Target;
	EJRPGBattleShot Shot = EJRPGBattleShot::Far;
	/** O enquadramento do quadro anterior, e o giro de sentido único indo pelo arco longo. */
	EJRPGBattleShot PrevShot = EJRPGBattleShot::Far;
	/** O blend de tempo fixo do plano geral para o menu (MenuEnterBlendSeconds) em curso, e quanto dele já passou. */
	bool bMenuBlend = false;
	float MenuBlendElapsed = 0.0f;
	/** Quem a tomada enquadrava no quadro anterior (para ver a troca de herói / de alvo nos menus). */
	int32 PrevShotSlot = INDEX_NONE;
	int32 PrevShotTargetSlot = INDEX_NONE;
	bool bYawLongWay = false;
	/** De quem é o enquadramento de agora e o alvo dele (INDEX_NONE quando não há). */
	int32 ShotSlot = INDEX_NONE;
	int32 ShotTargetSlot = INDEX_NONE;
	bool bHasPose = false;
	/** A varredura está na subida (a pose anda por conta própria, sem o ease-out). */
	bool bEntryDrifting = false;
	/** A pose de vitória já entrou para a câmera (o commit do clip zerou a rampa e o acumulador). */
	bool bVictoryCommitted = false;
	/** As poses vivas das colunas 1..N-1 da tela dividida (a 0 é Live), e se a divisão já foi vista (o primeiro quadro corta). */
	TArray<FJRPGBattleCameraPose> SplitLive;
	bool bSplitSeen = false;
	/** Quantos quadros da tela dividida já foram para o log (o diagnóstico da travada na entrada). */
	int32 SplitFramesLogged = 0;

	// O estado da ação (UpdateActionState): quem age e o alvo, a ação (pelo índice), o tipo, a escada do giro, o ângulo sorteado,
	// a distância, o primeiro golpe, a faixa do fim e o ramp da queda
	TWeakObjectPtr<AJRPGBattlePawn> ActionActor;
	TWeakObjectPtr<AJRPGBattlePawn> ActionTarget;
	int32 ActionIndex = INDEX_NONE;
	bool bInAction = false;
	bool bActionMelee = false;
	bool bActionSpirit = false;
	bool bActionStruck = false;
	float LadderUnits = 0.0f;
	int32 Style = 0;
	float ActionDepthUnits = 3072.0f;
	float DoneTimeLeft = 0.0f;
	float DeathRamp = 0.0f;

	// A câmera das Arts: a coluna sorteada da ação (ctx[+0x26D]), a rampa (ctx[+0x26E], 0..0xC8), o acumulador (ctx[+0x87C]) e a
	// trava das zeradas (ctx[+0x26F]); as rampas andam 8 por quadro de tela (480/s)
	int32 ArtColumn = 0;
	float ArtRamp = 0.0f;
	double ArtAccum = 0.0;
	int32 ArtLatch = 0;
	/** O passo (StartFrame) que quem age tocava no último quadro: um passo novo é um commit, que zera rampa, acumulador e trava. */
	int32 ArtCommitStepFrame = INDEX_NONE;
	/** O DT_ArtCamera lido (20 x 2), e se já tentou ler. */
	TArray<FIntPoint> ArtTracks;
	bool bArtTracksLoaded = false;
};
