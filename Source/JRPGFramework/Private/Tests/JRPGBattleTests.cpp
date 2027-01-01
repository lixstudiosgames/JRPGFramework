// Testes da luta (BATTLE_ROADMAP.md › Phase 5): sem mapa. As contas (UBattleFormulas) com as jogadas do RE,
// o exemplo "Vahn vs Evil Fly" do battle-formulas.md e a máquina de estados da luta (FJRPGBattleResolver):
// a tabela de falhas da Fase 5 e o teste de determinismo. Os combatentes são montados à mão; as Arts usam um
// DT_Arts de teste em memória (e o do projeto nos casos das Supers). Session Frontend › Automation, filtro
// "JRPG.Battle".

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Arts/ArtsData.h"
#include "Arts/JRPGArtsRules.h"
#include "Battle/BattleFormulas.h"
#include "Battle/BattleSubsystem.h"
#include "Battle/BattleTypes.h"
#include "Battle/HeroBattleData.h"
#include "Battle/JRPGBattleResolver.h"
#include "Battle/JRPGBattleRules.h"
#include "Battle/JRPGEncounterTypes.h"
#include "Core/CoreSubsystem.h"
#include "Inventory/ItemData.h"
#include "Engine/DataTable.h"
#include "UObject/Package.h"

#define JRPG_BATTLE_TEST_FLAGS (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

namespace JRPGBattleTests
{
	/** Uma fonte de sorteios que repete uma sequência fixa e, acabada, o último valor (como o seq_rng do RE). */
	struct FSequenceDraw
	{
		TArray<int32> Values;
		int32 Index = 0;
		int32 Count = 0;

		explicit FSequenceDraw(std::initializer_list<int32> InValues) : Values(InValues) {}

		int32 operator()()
		{
			++Count;
			const int32 Value = Values.IsEmpty() ? 0 : Values[FMath::Min(Index, Values.Num() - 1)];
			++Index;
			return Value;
		}
	};

	FJRPGMeleeInput Swing(int32 Atk, int32 Def)
	{
		FJRPGMeleeInput In;
		In.BaseOffense = Atk;
		In.DefenderDefense = Def;
		In.PowerByte = 0x0C;   // o multiplicador 12, como o `command_scalar` padrão dos testes do RE
		In.Juggle = 0;         // o combo_scale do RE começa em 0 nesses casos
		return In;
	}

	int32 Damage(const FJRPGMeleeInput& In, std::initializer_list<int32> Draws)
	{
		FSequenceDraw Draw(Draws);
		return UBattleFormulas::ResolveMelee(In, [&Draw]() { return Draw(); }).Damage;
	}

// Os testes ficam dentro do namespace (como os das Arts): nada de using namespace no escopo global.

// --- Bytes de poder --------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattlePowerBytesTest, "JRPG.Battle.PowerBytes", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattlePowerBytesTest::RunTest(const FString& Parameters)
{
	// 0x0C..0x10 percorrem [12,18,20,22,28] em ordem; o % 5 repete
	for (int32 i = 0; i < 5; ++i)
	{
		TestEqual(FString::Printf(TEXT("escalar de 0x%02X"), 0x0C + i), UBattleFormulas::PowerScalar(0x0C + i), UBattleFormulas::PowerScalars[i]);
		TestEqual(FString::Printf(TEXT("escalar de 0x%02X"), 0x16 + i), UBattleFormulas::PowerScalar(0x16 + i), UBattleFormulas::PowerScalars[i]);
	}
	TestEqual(TEXT("o golpe simples de cima é poder 20"), UBattleFormulas::PowerScalar(0x18), 20);
	TestEqual(TEXT("o golpe simples de baixo é poder 20"), UBattleFormulas::PowerScalar(0x1D), 20);
	// (b - 0x0C) % 10 < 5 bate na defesa de cima; 0x0C..0x10 cima, 0x11..0x15 baixo, 0x16..0x1A cima, 0x1B..0x1F baixo
	for (int32 b = 0x0C; b <= 0x1F; ++b)
	{
		const bool bUpper = (b <= 0x10) || (b >= 0x16 && b <= 0x1A);
		TestEqual(FString::Printf(TEXT("0x%02X bate em cima"), b), UBattleFormulas::TargetsUpper(b), bUpper);
	}
	TestTrue(TEXT("0x18 é UDF"), UBattleFormulas::TargetsUpper(0x18));
	TestFalse(TEXT("0x1D é LDF"), UBattleFormulas::TargetsUpper(0x1D));
	TestEqual(TEXT("o peso do bloqueio"), UBattleFormulas::BlockScalar(0x0C), 6);
	TestEqual(TEXT("o peso do bloqueio, 5º"), UBattleFormulas::BlockScalar(0x10), 2);

	// O miss pela altura: só o herói; de 0x16 para cima alcança tudo; classe 2 (voando) e 3 (baixo)
	TestFalse(TEXT("monstro nunca erra pela altura"), UBattleFormulas::LimbMisses(false, 0x11, 2));
	TestFalse(TEXT("classe 0 alcança tudo"), UBattleFormulas::LimbMisses(true, 0x11, 0));
	for (int32 b = 0x0C; b <= 0x1F; ++b)
	{
		TestEqual(FString::Printf(TEXT("classe 2, 0x%02X"), b), UBattleFormulas::LimbMisses(true, b, 2), b >= 0x11 && b < 0x16);
		TestEqual(FString::Printf(TEXT("classe 3, 0x%02X"), b), UBattleFormulas::LimbMisses(true, b, 3), b < 0x11);
	}
	// Os quatro bytes dos registros de golpe do disco: os livres (0x16+) alcançam todo mundo; os restritos não
	for (const int32 Free : { UBattleFormulas::SwingFreeHighByte, UBattleFormulas::SwingFreeLowByte })
	{
		TestFalse(TEXT("o golpe livre alcança o voador"), UBattleFormulas::LimbMisses(true, Free, 2));
		TestFalse(TEXT("o golpe livre alcança o baixo"), UBattleFormulas::LimbMisses(true, Free, 3));
	}
	TestTrue(TEXT("o chute baixo restrito (0x13) erra o voador"), UBattleFormulas::LimbMisses(true, UBattleFormulas::SwingRestrictedLowByte, 2));
	TestFalse(TEXT("e alcança o baixo"), UBattleFormulas::LimbMisses(true, UBattleFormulas::SwingRestrictedLowByte, 3));
	TestTrue(TEXT("o chute alto restrito (0x0E) erra o baixo"), UBattleFormulas::LimbMisses(true, UBattleFormulas::SwingRestrictedHighByte, 3));
	TestFalse(TEXT("e alcança o voador"), UBattleFormulas::LimbMisses(true, UBattleFormulas::SwingRestrictedHighByte, 2));
	// Os quatro são poder 20; 0x18 e 0x0E batem em cima (UDF), 0x1D e 0x13 embaixo (LDF)
	for (const int32 Byte : { 0x18, 0x1D, 0x0E, 0x13 })
	{
		TestEqual(FString::Printf(TEXT("0x%02X é poder 20"), Byte), UBattleFormulas::PowerScalar(Byte), 20);
	}
	TestTrue(TEXT("0x0E bate em cima"), UBattleFormulas::TargetsUpper(0x0E));
	TestFalse(TEXT("0x13 bate embaixo"), UBattleFormulas::TargetsUpper(0x13));

	// Os bytes que o herói produz: o golpe simples (a seção padrão do arquivo de batalha de cada um) e o das Arts
	// (HitPower x HitTarget). Vahn: chute alto livre; Noa e Gala: restrito. O chute baixo é restrito em todos; o Terra
	// da Noa, que é o braço esquerdo dela (o Ra-Seru), é 0x1D
	for (const FName Hero : { FName(TEXT("Vahn")), FName(TEXT("Noa")), FName(TEXT("Gala")) })
	{
		TestEqual(FString::Printf(TEXT("%s: Arms"), *Hero.ToString()), UBattleFormulas::DefaultSwingPowerByte(Hero, EJRPGArtButton::Arms), 0x18);
		TestEqual(FString::Printf(TEXT("%s: Low"), *Hero.ToString()), UBattleFormulas::DefaultSwingPowerByte(Hero, EJRPGArtButton::Low), 0x13);
	}
	TestEqual(TEXT("Vahn: Ra-Seru"), UBattleFormulas::DefaultSwingPowerByte(TEXT("Vahn"), EJRPGArtButton::RaSeru), 0x18);
	TestEqual(TEXT("Vahn: High"), UBattleFormulas::DefaultSwingPowerByte(TEXT("Vahn"), EJRPGArtButton::High), 0x18);
	TestEqual(TEXT("Noa: Ra-Seru (Terra)"), UBattleFormulas::DefaultSwingPowerByte(TEXT("Noa"), EJRPGArtButton::RaSeru), 0x1D);
	TestEqual(TEXT("Noa: High"), UBattleFormulas::DefaultSwingPowerByte(TEXT("Noa"), EJRPGArtButton::High), 0x0E);
	TestEqual(TEXT("Gala: Ra-Seru"), UBattleFormulas::DefaultSwingPowerByte(TEXT("Gala"), EJRPGArtButton::RaSeru), 0x18);
	TestEqual(TEXT("Gala: High"), UBattleFormulas::DefaultSwingPowerByte(TEXT("Gala"), EJRPGArtButton::High), 0x0E);
	// O equipamento manda no padrão: as War God Boots do Gala trazem o chute baixo livre (0x1D) e o alto livre (0x18)
	FJRPGCombatant Gala;
	Gala.Key = TEXT("Gala");
	TestEqual(TEXT("sem equipamento, o padrão"), UBattleFormulas::SwingPowerByte(Gala, EJRPGArtButton::Low), 0x13);
	Gala.SwingBytes = { 0, 0, 0x18, 0x1D };
	TestEqual(TEXT("War God Boots: Low"), UBattleFormulas::SwingPowerByte(Gala, EJRPGArtButton::Low), 0x1D);
	TestEqual(TEXT("War God Boots: High"), UBattleFormulas::SwingPowerByte(Gala, EJRPGArtButton::High), 0x18);
	TestEqual(TEXT("um 0 no índice volta ao padrão"), UBattleFormulas::SwingPowerByte(Gala, EJRPGArtButton::Arms), 0x18);
	TestEqual(TEXT("e o Ra-Seru dele também"), UBattleFormulas::SwingPowerByte(Gala, EJRPGArtButton::RaSeru), 0x18);
	const int32 Powers[5] = { 12, 18, 20, 22, 28 };
	for (int32 i = 0; i < 5; ++i)
	{
		const int32 Upper = UBattleFormulas::ArtPowerByte(Powers[i], EJRPGArtHitTarget::Upper);
		const int32 Lower = UBattleFormulas::ArtPowerByte(Powers[i], EJRPGArtHitTarget::Lower);
		const int32 Short = UBattleFormulas::ArtPowerByte(Powers[i], EJRPGArtHitTarget::UpperMissesShort);
		const int32 Floating = UBattleFormulas::ArtPowerByte(Powers[i], EJRPGArtHitTarget::LowerMissesFloating);
		TestEqual(TEXT("Upper"), Upper, 0x16 + i);
		TestEqual(TEXT("Lower"), Lower, 0x1B + i);
		TestEqual(TEXT("UpperMissesShort"), Short, 0x0C + i);
		TestEqual(TEXT("LowerMissesFloating"), Floating, 0x11 + i);
		// o byte volta ao multiplicador e à defesa que a linha pediu
		for (const int32 Byte : { Upper, Lower, Short, Floating })
		{
			TestEqual(TEXT("o multiplicador volta"), UBattleFormulas::PowerScalar(Byte), Powers[i]);
		}
		TestTrue(TEXT("Upper bate em UDF"), UBattleFormulas::TargetsUpper(Upper));
		TestFalse(TEXT("Lower bate em LDF"), UBattleFormulas::TargetsUpper(Lower));
		TestTrue(TEXT("UpperMissesShort bate em UDF"), UBattleFormulas::TargetsUpper(Short));
		TestFalse(TEXT("LowerMissesFloating bate em LDF"), UBattleFormulas::TargetsUpper(Floating));
		// e o miss: o "Lower, misses floating" erra o voador (classe 2) e o "Upper, misses short" o baixo (classe 3)
		TestTrue(TEXT("Lower misses floating"), UBattleFormulas::LimbMisses(true, Floating, 2));
		TestFalse(TEXT("Lower misses floating alcança o baixo"), UBattleFormulas::LimbMisses(true, Floating, 3));
		TestTrue(TEXT("Upper misses short"), UBattleFormulas::LimbMisses(true, Short, 3));
		TestFalse(TEXT("Upper misses short alcança o voador"), UBattleFormulas::LimbMisses(true, Short, 2));
		TestFalse(TEXT("Upper alcança todos"), UBattleFormulas::LimbMisses(true, Upper, 2) || UBattleFormulas::LimbMisses(true, Upper, 3));
	}
	return true;
}

// --- Elemento --------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleElementTest, "JRPG.Battle.Element", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleElementTest::RunTest(const FString& Parameters)
{
	using E = EJRPGElement;
	// O mesmo elemento 96, inclusive o trovão
	for (const E Element : { E::Fire, E::Water, E::Earth, E::Wind, E::Thunder, E::Light, E::Dark })
	{
		TestEqual(TEXT("o mesmo elemento"), UBattleFormulas::ElementPercent(Element, Element), 96);
	}
	// Os pares opostos 104, nos dois sentidos
	TestEqual(TEXT("fogo contra água"), UBattleFormulas::ElementPercent(E::Fire, E::Water), 104);
	TestEqual(TEXT("água contra fogo"), UBattleFormulas::ElementPercent(E::Water, E::Fire), 104);
	TestEqual(TEXT("terra contra vento"), UBattleFormulas::ElementPercent(E::Earth, E::Wind), 104);
	TestEqual(TEXT("vento contra terra"), UBattleFormulas::ElementPercent(E::Wind, E::Earth), 104);
	TestEqual(TEXT("luz contra trevas"), UBattleFormulas::ElementPercent(E::Light, E::Dark), 104);
	TestEqual(TEXT("trevas contra luz"), UBattleFormulas::ElementPercent(E::Dark, E::Light), 104);
	// O trovão ataca todo mundo a 102 (98 contra trevas, 100 contra luz, 100 contra o neutro)
	TestEqual(TEXT("trovão contra fogo"), UBattleFormulas::ElementPercent(E::Thunder, E::Fire), 102);
	TestEqual(TEXT("trovão contra terra"), UBattleFormulas::ElementPercent(E::Thunder, E::Earth), 102);
	TestEqual(TEXT("trovão contra trevas"), UBattleFormulas::ElementPercent(E::Thunder, E::Dark), 98);
	TestEqual(TEXT("trovão contra luz"), UBattleFormulas::ElementPercent(E::Thunder, E::Light), 100);
	TestEqual(TEXT("ninguém ataca o trovão a 102"), UBattleFormulas::ElementPercent(E::Fire, E::Thunder), 100);
	// O resto e o neutro 100
	TestEqual(TEXT("fogo contra vento"), UBattleFormulas::ElementPercent(E::Fire, E::Wind), 100);
	TestEqual(TEXT("neutro ataca"), UBattleFormulas::ElementPercent(E::None, E::Fire), 100);
	TestEqual(TEXT("contra neutro"), UBattleFormulas::ElementPercent(E::Fire, E::None), 100);
	TestEqual(TEXT("Evil é neutro"), UBattleFormulas::ElementPercent(E::Evil, E::Light), 100);
	return true;
}

// --- Dobra de equipamento --------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleFoldTest, "JRPG.Battle.EquipmentFold", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleFoldTest::RunTest(const FString& Parameters)
{
	// Weapon, Ra-Seru (o tier), Shoes, Body, Head — o exemplo do RE (Vahn: faca 98, Ra-Seru 100, botas 86)
	const TArray<int32> Pieces = { 98, 100, 86, 5, 3 };
	using S = EJRPGHitSource;
	TestEqual(TEXT("Arms: ½ da arma"), UBattleFormulas::EquipmentFold(S::Arms, Pieces), 49);
	TestEqual(TEXT("Ra-Seru: ½ do tier"), UBattleFormulas::EquipmentFold(S::RaSeru, Pieces), 50);
	TestEqual(TEXT("High: ½ do calçado"), UBattleFormulas::EquipmentFold(S::High, Pieces), 43);
	TestEqual(TEXT("Low: ½ do calçado"), UBattleFormulas::EquipmentFold(S::Low, Pieces), 43);
	TestEqual(TEXT("o starter não dobra nada"), UBattleFormulas::EquipmentFold(S::Starter, Pieces), 0);
	TestEqual(TEXT("o monstro não dobra nada"), UBattleFormulas::EquipmentFold(S::Monster, Pieces), 0);
	TestEqual(TEXT("uma Art: ½ da soma das cinco"), UBattleFormulas::EquipmentFold(S::Art, Pieces), (98 + 100 + 86 + 5 + 3) / 2);
	// O ½ trunca: 5 >> 1 = 2
	TestEqual(TEXT("o ½ trunca"), UBattleFormulas::EquipmentFold(S::Arms, TArray<int32>({ 5 })), 2);
	TestEqual(TEXT("sem peças"), UBattleFormulas::EquipmentFold(S::Art, TArray<int32>()), 0);
	return true;
}

// --- O núcleo do dano ------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleMeleeTest, "JRPG.Battle.Melee", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleMeleeTest::RunTest(const FString& Parameters)
{
	// Os casos à mão do RE (crates/engine-battle-vm/tests/battle_physical_predamage.rs), com rand() = 0
	// atk 100, poder 12, def 10: raw = (100*12)>>4 = 75, guard 10, passa (10 + 14 < 75): 65
	TestEqual(TEXT("um golpe que passa"), Damage(Swing(100, 10), { 0 }), 65);

	// o HP do atacante soma HP >> 8
	FJRPGMeleeInput WithHP = Swing(100, 10);
	WithHP.AttackerHP = 1024;
	TestEqual(TEXT("HP >> 8"), Damage(WithHP, { 0 }), 69);

	// o azarão: atk 10 contra def 400 não vira 1, vira o piso do chip (guard + 3)
	TestEqual(TEXT("azarão, piso do chip"), Damage(Swing(10, 400), { 0 }), 3);
	// e cresce com o atacante: atk 400 contra def 4000: 4000 + ((300*3>>2)*12>>6 = 42): dano 42
	TestEqual(TEXT("azarão, remendo"), Damage(Swing(400, 4000), { 0 }), 42);

	// a Art: 75 * 13 / 10 = 97, dano 87
	FJRPGMeleeInput Art = Swing(100, 10);
	Art.bArt = true;
	TestEqual(TEXT("Art x13/10"), Damage(Art, { 0 }), 87);

	// o Spirit triplica a defesa: 75 - 30
	FJRPGMeleeInput Spirit = Swing(100, 10);
	Spirit.bDefenderGuarding = true;
	TestEqual(TEXT("Spirit"), Damage(Spirit, { 0 }), 45);

	// o elemento escala o ataque: 75 * 50 / 100 = 37, dano 27
	FJRPGMeleeInput Elem = Swing(100, 10);
	Elem.ElementPercent = 50;
	TestEqual(TEXT("elemento"), Damage(Elem, { 0 }), 27);
	// a Art leva o elemento duas vezes: 75 -> 97 -> 97*80/100 = 77 -> 77*80/100 = 61, dano 51
	FJRPGMeleeInput ArtElem = Swing(100, 10);
	ArtElem.bArt = true;
	ArtElem.ElementPercent = 80;
	TestEqual(TEXT("a Art toma o elemento duas vezes"), Damage(ArtElem, { 0 }), 51);

	// o teto: o excesso acima de Defense + 9999 é cortado
	TestEqual(TEXT("teto 9999"), Damage(Swing(60000, 0), { 0 }), 9999);

	// os sorteios: um golpe que passa gasta 2 (ataque, defesa); o azarão +1 (remendo) e o piso +1
	FSequenceDraw Clearing({ 0 });
	UBattleFormulas::ResolveMelee(Swing(100, 10), [&Clearing]() { return Clearing(); });
	TestEqual(TEXT("dois sorteios"), Clearing.Count, 2);
	FSequenceDraw Underdog({ 0 });
	const FJRPGMeleeResult Rewritten = UBattleFormulas::ResolveMelee(Swing(10, 400), [&Underdog]() { return Underdog(); });
	TestEqual(TEXT("ataque, defesa, remendo e piso"), Underdog.Count, 4);
	TestTrue(TEXT("marcado como azarão"), Rewritten.bUnderdog);

	// nunca zero: todo golpe que acerta dá pelo menos 3
	for (int32 Atk : { 1, 10, 50, 200 })
	{
		for (int32 Def : { 0, 20, 300, 5000 })
		{
			for (int32 Draw : { 0, 3, 7 })
			{
				TestTrue(FString::Printf(TEXT("atk %d def %d: dano >= 3"), Atk, Def), Damage(Swing(Atk, Def), { Draw }) >= 3);
			}
		}
	}

	// Mais ataque, mais dano; mais defesa, menos
	int32 Previous = 0;
	for (int32 Atk : { 10, 40, 100, 400, 1000 })
	{
		const int32 D = Damage(Swing(Atk, 200), { 0 });
		TestTrue(FString::Printf(TEXT("atk %d não bate menos que o anterior"), Atk), D >= Previous);
		Previous = D;
	}
	Previous = MAX_int32;
	for (int32 Def : { 0, 50, 200, 800, 4000 })
	{
		const int32 D = Damage(Swing(500, Def), { 0 });
		TestTrue(FString::Printf(TEXT("def %d não deixa passar mais que a anterior"), Def), D <= Previous);
		Previous = D;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleEvilFlyTest, "JRPG.Battle.EvilFly", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleEvilFlyTest::RunTest(const FString& Parameters)
{
	// O exemplo resolvido do RE (battle-formulas.md › "Worked example - Vahn vs Evil Fly", o playtest do
	// ZetaPhoenix): Vahn ATK base 188, arma 98, calçado 86, Ra-Seru 100, HP 2747; Evil Fly UDF 42 / LDF 49,
	// elemento neutro. O combo: braço esquerdo, braço direito, depois a Hyper Elbow (poder 20, LDF).
	// Os sorteios são os que ele observou (jogada do ataque, jogada da defesa).
	//
	// O RE soma um termo de distância à defesa do 1º golpe (42*30/1024 = 1) que este remake larga (as posições
	// não alimentam as regras, Deliberate departures): o golpe 1 dá 275 aqui e 274 lá. Os outros dois batem.
	const TArray<int32> Pieces = { 98, 100, 86, 0, 0 };

	auto Hit = [&](EJRPGHitSource Source, int32 PowerByte, int32 Juggle, bool bArt, int32 Def, int32 AttackDraw, int32 DefenseDraw) -> FJRPGMeleeResult
	{
		FJRPGMeleeInput In;
		In.BaseOffense = 188 + UBattleFormulas::EquipmentFold(Source, Pieces);
		In.AttackerHP = 2747;
		In.DefenderDefense = Def;
		In.PowerByte = PowerByte;
		In.Juggle = Juggle;
		In.bArt = bArt;
		FSequenceDraw Draw({ AttackDraw, DefenseDraw });
		return UBattleFormulas::ResolveMelee(In, [&Draw]() { return Draw(); });
	};

	// 1 - braço esquerdo: 188 + 98/2 = 237; +7 -> 244; 244*20>>4 = 305; +10 (HP) +3 (juggle 1: 237>>6) = 318; UDF 42+1 = 43
	const FJRPGMeleeResult H1 = Hit(EJRPGHitSource::Arms, 0x18, 1, false, 42, 7, 1);
	TestEqual(TEXT("golpe 1, o ataque"), H1.Offense, 318);
	TestEqual(TEXT("golpe 1, a defesa"), H1.Defense, 43);
	TestEqual(TEXT("golpe 1, o dano"), H1.Damage, 275);

	// 2 - braço direito: 188 + 100/2 = 238; +10 -> 248; 248*20>>4 = 310; +10 +7 (juggle 2: 2*238>>6) = 327; UDF 42+2 = 44
	const FJRPGMeleeResult H2 = Hit(EJRPGHitSource::RaSeru, 0x18, 2, false, 42, 10, 2);
	TestEqual(TEXT("golpe 2, o ataque"), H2.Offense, 327);
	TestEqual(TEXT("golpe 2, a defesa"), H2.Defense, 44);
	TestEqual(TEXT("golpe 2, o dano"), H2.Damage, 283);

	// 3 - a Art: 188 + (98+100+86)/2 = 330; +20 -> 350; 350*20>>4 = 437; +10 +5 = 452; x13/10 = 587; LDF 49+2 = 51
	const int32 HyperElbow = UBattleFormulas::ArtPowerByte(20, EJRPGArtHitTarget::Lower);
	const FJRPGMeleeResult H3 = Hit(EJRPGHitSource::Art, HyperElbow, 1, true, 49, 20, 2);
	TestEqual(TEXT("golpe 3, o ataque"), H3.Offense, 587);
	TestEqual(TEXT("golpe 3, a defesa"), H3.Defense, 51);
	TestEqual(TEXT("golpe 3, o dano"), H3.Damage, 536);
	TestFalse(TEXT("o golpe 3 não precisou do remendo"), H3.bUnderdog);

	// Com o ATK do menu (tudo equipado) em vez do base, o golpe 1 sairia de 472: o que a regra evita
	TestEqual(TEXT("o Base Offense do golpe 1"), 188 + UBattleFormulas::EquipmentFold(EJRPGHitSource::Arms, Pieces), 237);
	return true;
}

// --- Bloqueio --------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleBlockTest, "JRPG.Battle.Block", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleBlockTest::RunTest(const FString& Parameters)
{
	FJRPGBlockInput In;
	In.AttackerSPD = 50;
	In.AttackerATK = 100;   // 50 + 80 = 130
	In.DefenderSPD = 40;
	In.DefenderATK = 50;    // 40 + 40 = 80
	In.PowerByte = 0x0C;    // peso 6

	// a = max(130, 80) = 130; a += (0 % 130) * 6 >> 1 = 130; d += 79 % 80 -> 159: bloqueia (130 < 159)
	FSequenceDraw Block({ 0, 79 });
	TestTrue(TEXT("o defensor bloqueia"), UBattleFormulas::RollBlock(In, [&Block]() { return Block(); }));
	TestEqual(TEXT("dois sorteios"), Block.Count, 2);

	// a += (129 % 130) * 6 >> 1 = 129*3 = 387 -> 517; d += 0 -> 80: não bloqueia
	FSequenceDraw Land({ 129, 0 });
	TestFalse(TEXT("o golpe acerta"), UBattleFormulas::RollBlock(In, [&Land]() { return Land(); }));

	// uma Art do atacante x3/2: 130 -> 195 contra d = 80 + 79 = 159: não bloqueia
	FJRPGBlockInput ArtIn = In;
	ArtIn.bAttackerArt = true;
	FSequenceDraw ArtDraw({ 0, 79 });
	TestFalse(TEXT("a Art atropela o bloqueio"), UBattleFormulas::RollBlock(ArtIn, [&ArtDraw]() { return ArtDraw(); }));

	// o Spirit do defensor x3/2: d = 80 + 20 = 100 -> 150 contra a = 130 + 0 = 130: bloqueia
	FJRPGBlockInput SpiritIn = In;
	SpiritIn.bDefenderSpirit = true;
	FSequenceDraw SpiritDraw({ 0, 20 });
	TestTrue(TEXT("o Spirit ajuda"), UBattleFormulas::RollBlock(SpiritIn, [&SpiritDraw]() { return SpiritDraw(); }));

	// soma zero dos dois lados: não bloqueia e não sorteia
	FJRPGBlockInput Zero;
	FSequenceDraw None({ 0 });
	TestFalse(TEXT("soma zero"), UBattleFormulas::RollBlock(Zero, [&None]() { return None(); }));
	TestEqual(TEXT("e nenhum sorteio"), None.Count, 0);
	return true;
}

// Os termos da aproximação do original (ctx[+0x6D2] / ctx[+0x6D4]; block.rs e physical.rs do RE)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleApproachTermsTest, "JRPG.Battle.ApproachTerms", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleApproachTermsTest::RunTest(const FString& Parameters)
{
	FJRPGBlockInput In;
	In.AttackerSPD = 50;
	In.AttackerATK = 100;   // 130
	In.DefenderSPD = 40;
	In.DefenderATK = 50;    // 80
	In.PowerByte = 0x0C;

	// De frente o mesmo sorteio do JRPG.Battle.Block bloqueia (130 < 80 + 79)...
	FSequenceDraw FaceOn({ 0, 79 });
	TestTrue(TEXT("de frente bloqueia"), UBattleFormulas::RollBlock(In, [&FaceOn]() { return FaceOn(); }));
	// ...uns 10 graus fora (0x71 = 113) somam ao atacante: 243 contra 159, não bloqueia
	FJRPGBlockInput Angled = In;
	Angled.AttackRamp = 113;
	FSequenceDraw AngledDraw({ 0, 79 });
	TestFalse(TEXT("de lado não bloqueia"), UBattleFormulas::RollBlock(Angled, [&AngledDraw]() { return AngledDraw(); }));

	// A caminhada longa soma ao defensor: sem ela 130 contra 80 + 579 % 80 = 99 acerta; com 500, 580 contra 580 + 579 bloqueia
	FSequenceDraw NoWalk({ 0, 579 });
	TestFalse(TEXT("sem a caminhada acerta"), UBattleFormulas::RollBlock(In, [&NoWalk]() { return NoWalk(); }));
	FJRPGBlockInput Walked = In;
	Walked.GuardRamp = 500;
	FSequenceDraw WalkDraw({ 0, 579 });
	TestTrue(TEXT("com a caminhada bloqueia"), UBattleFormulas::RollBlock(Walked, [&WalkDraw]() { return WalkDraw(); }));

	// No dano: (0x800 * 320) >> 16 = 10 a mais no ataque; (100 * 64) >> 10 = 6 a mais na defesa (mesmos sorteios)
	FJRPGMeleeInput Melee;
	Melee.BaseOffense = 320;
	Melee.DefenderDefense = 100;
	FSequenceDraw PlainDraw({ 0, 0, 0, 0 });
	const FJRPGMeleeResult Plain = UBattleFormulas::ResolveMelee(Melee, [&PlainDraw]() { return PlainDraw(); });
	FJRPGMeleeInput Ramped = Melee;
	Ramped.AttackRamp = 0x800;
	Ramped.GuardRamp = 64;
	FSequenceDraw RampedDraw({ 0, 0, 0, 0 });
	const FJRPGMeleeResult WithRamps = UBattleFormulas::ResolveMelee(Ramped, [&RampedDraw]() { return RampedDraw(); });
	TestEqual(TEXT("o ângulo soma atk/32 de costas"), WithRamps.Offense - Plain.Offense, 10);
	TestEqual(TEXT("a caminhada soma def*ramp/1024"), WithRamps.Defense - Plain.Defense, 6);
	return true;
}

// --- Iniciativa e a fila da IA ---------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleInitiativeTest, "JRPG.Battle.Initiative", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleInitiativeTest::RunTest(const FString& Parameters)
{
	auto Key = [](bool bHero, int32 SPD, int32 HP, int32 MaxHP, bool bSlow, int32 Draw)
	{
		FSequenceDraw D({ Draw });
		return UBattleFormulas::InitiativeKey(bHero, SPD, HP, MaxHP, bSlow, [&D]() { return D(); });
	};

	// SPD + rand % (SPD/2 + 1) + 1; sem ferimento o termo do HP é 0
	TestEqual(TEXT("chave base"), Key(true, 40, 100, 100, false, 0), 41);
	TestEqual(TEXT("com o sorteio no máximo"), Key(true, 40, 100, 100, false, 20), 61);
	TestEqual(TEXT("o módulo nunca é zero"), Key(true, 0, 100, 100, false, 5), 1);

	// o herói ferido ganha mais: abaixo de ¼ (faltante >> 4), abaixo de ½ (>> 5), o resto (>> 6)
	TestEqual(TEXT("herói abaixo de ¼"), Key(true, 0, 100, 1024, false, 0), 1 + (924 >> 4));
	TestEqual(TEXT("herói abaixo de ½"), Key(true, 0, 500, 1024, false, 0), 1 + (524 >> 5));
	TestEqual(TEXT("herói quase inteiro"), Key(true, 0, 1000, 1024, false, 0), 1 + (24 >> 6));
	// o monstro ferido quase não ganha: >> 10
	TestEqual(TEXT("monstro ferido"), Key(false, 0, 100, 1024, false, 0), 1 + (924 >> 10));
	TestTrue(TEXT("o herói ganha mais que o monstro"), Key(true, 0, 100, 1024, false, 0) > Key(false, 0, 100, 1024, false, 0));
	// HP acima do máximo não vira bônus enorme
	TestEqual(TEXT("HP acima do máximo"), Key(true, 0, 900, 100, false, 0), 1);
	// Slow divide por 2
	TestEqual(TEXT("Slow"), Key(true, 40, 100, 100, true, 0), 41 >> 1);

	// O próximo a agir: a maior chave; empates sorteados como o original
	auto Pick = [](std::initializer_list<int32> Keys, int32 Draw)
	{
		FSequenceDraw D({ Draw });
		return UBattleFormulas::PickByInitiative(TArray<int32>(Keys), [&D]() { return D(); });
	};
	TestEqual(TEXT("a maior chave"), Pick({ 5, 9, 7 }, 0), 1);
	TestEqual(TEXT("a maior no assento 0"), Pick({ 9, 5, 7 }, 0), 0);
	// [5, 9, 9]: a lista é [1, 1, 2] (o 1 entra duas vezes, quem sobe o máximo): rand % 3 -> 1, 1, 2
	TestEqual(TEXT("empate, sorteio 0"), Pick({ 5, 9, 9 }, 0), 1);
	TestEqual(TEXT("empate, sorteio 1"), Pick({ 5, 9, 9 }, 1), 1);
	TestEqual(TEXT("empate, sorteio 2"), Pick({ 5, 9, 9 }, 2), 2);
	// [9, 5, 9]: o assento 0 já tem o máximo: a lista é [0, 2], rand % 2 -> 0, 2
	TestEqual(TEXT("empate com o assento 0, sorteio 0"), Pick({ 9, 5, 9 }, 0), 0);
	TestEqual(TEXT("empate com o assento 0, sorteio 1"), Pick({ 9, 5, 9 }, 1), 2);
	// todas gastas: nada, e nenhum sorteio
	FSequenceDraw Spent({ 0 });
	TestEqual(TEXT("todas as chaves gastas"), UBattleFormulas::PickByInitiative(TArray<int32>({ 0, 0, 0 }), [&Spent]() { return Spent(); }), (int32)INDEX_NONE);
	TestEqual(TEXT("sem sorteio"), Spent.Count, 0);

	// A mesma semente dá a mesma sequência de escolhas
	for (int32 Seed = 1; Seed <= 6; ++Seed)
	{
		FRandomStream A(Seed);
		FRandomStream B(Seed);
		TArray<int32> KeysA = { 12, 30, 30, 30, 7 };
		TArray<int32> KeysB = KeysA;
		TArray<int32> OrderA;
		TArray<int32> OrderB;
		for (int32 n = 0; n < 5; ++n)
		{
			const int32 PA = UBattleFormulas::PickByInitiative(KeysA, A);
			const int32 PB = UBattleFormulas::PickByInitiative(KeysB, B);
			OrderA.Add(PA);
			OrderB.Add(PB);
			if (PA != INDEX_NONE) { KeysA[PA] = 0; }
			if (PB != INDEX_NONE) { KeysB[PB] = 0; }
		}
		TestTrue(FString::Printf(TEXT("semente %d: a mesma ordem"), Seed), OrderA == OrderB);
		TestFalse(TEXT("ninguém age duas vezes"), OrderA.Num() != 5 || OrderA.Contains(INDEX_NONE));
		TArray<int32> Sorted = OrderA;
		Sorted.Sort();
		TestTrue(TEXT("todos agem uma vez"), Sorted == TArray<int32>({ 0, 1, 2, 3, 4 }));
		TestEqual(TEXT("o 30 agem antes do 12 e do 7"), OrderA.Contains(4) && OrderA.Find(4) == 4, true);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleEnemyQueueTest, "JRPG.Battle.EnemyQueue", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleEnemyQueueTest::RunTest(const FString& Parameters)
{
	auto Queue = [](const TArray<int32>& Costs, int32 Gauge, std::initializer_list<int32> Draws)
	{
		FSequenceDraw D(Draws);
		return UBattleFormulas::EnemySwingQueue(Costs, Gauge, [&D]() { return D(); });
	};

	// Os casos do RE (enemy_budget.rs): um golpe de custo 20, gauge 60: exatamente 3
	TestEqual(TEXT("60 / 20 = 3 golpes"), Queue({ 20 }, 60, { 0 }).Num(), 3);
	// custo zero nunca esvazia o gauge: o teto de 15
	TestEqual(TEXT("teto de 15 golpes"), Queue({ 0 }, 100, { 0 }).Num(), UBattleFormulas::MaxEnemyActions);
	// o gauge paga um custo 30 uma vez só
	TestEqual(TEXT("um golpe"), Queue({ 30 }, 30, { 0 }).Num(), 1);
	// o sorteio que não paga conta uma falta, e o seguinte barato entra: 4 golpes do índice 1 (40 / 10)
	const TArray<int32> Two = Queue({ 50, 10 }, 40, { 0, 1, 1, 1, 1 });
	int32 Cheap = 0;
	for (const int32 Pick : Two) { Cheap += Pick == 1 ? 1 : 0; }
	TestEqual(TEXT("quatro golpes baratos"), Cheap, 4);
	TestFalse(TEXT("o caro nunca é pago"), Two.Contains(0));
	// 0xFF é o "não é ataque" do original
	TestTrue(TEXT("0xFF nunca entra"), Queue({ 0xFF }, 100, { 0 }).IsEmpty());
	// sem candidato nenhum, nenhum sorteio
	FSequenceDraw None({ 0 });
	TestTrue(TEXT("sem candidatos"), UBattleFormulas::EnemySwingQueue(TArray<int32>(), 100, [&None]() { return None(); }).IsEmpty());
	TestEqual(TEXT("sem sorteio"), None.Count, 0);
	return true;
}

// --- Tempo e sorteios ------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleTimeTest, "JRPG.Battle.Time", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleTimeTest::RunTest(const FString& Parameters)
{
	// Escala 8, rate 2: 2 quadros lógicos por quadro do clip (30 quadros por segundo no relógio de 60)
	TestEqual(TEXT("40 quadros de clip"), UBattleFormulas::ClipFramesToSteps(40, 8, 2), 80);
	TestEqual(TEXT("rate 1 é metade da velocidade"), UBattleFormulas::ClipFramesToSteps(40, 8, 1), 160);
	TestEqual(TEXT("a Art a escala 4"), UBattleFormulas::ClipFramesToSteps(40, 4, 2), 160);
	TestEqual(TEXT("depois do SpecialStarter, escala 2"), UBattleFormulas::ClipFramesToSteps(40, 2, 2), 320);
	TestEqual(TEXT("clip vazio"), UBattleFormulas::ClipFramesToSteps(0, 8, 2), 0);
	TestEqual(TEXT("arredonda para cima"), UBattleFormulas::ClipFramesToSteps(1, 8, 3), 2);
	// O golpe do Gimard (beat 7, rate 2): dispara no quadro 6 do clip -> 12 quadros lógicos
	TestEqual(TEXT("o golpe do Gimard"), UBattleFormulas::HitStepForBeat(7, 8, 2), 12);
	TestEqual(TEXT("beat 1 dispara no começo"), UBattleFormulas::HitStepForBeat(1, 8, 2), 0);

	// As janelas de juggle medidas pelo RE (battle-formulas.md › The juggle window)
	TestEqual(TEXT("Rogue f1/2"), UBattleFormulas::ReactionWindow(1, 8, 2), 2);
	TestEqual(TEXT("Gobu Gobu f8/2"), UBattleFormulas::ReactionWindow(8, 8, 2), 16);
	TestEqual(TEXT("Zeto f16/2"), UBattleFormulas::ReactionWindow(16, 8, 2), 32);
	TestEqual(TEXT("Caruban f10/1"), UBattleFormulas::ReactionWindow(10, 8, 1), 40);
	TestEqual(TEXT("Vahn f3/1"), UBattleFormulas::ReactionWindow(3, 8, 1), 12);
	TestEqual(TEXT("Gilium f8/2 sob uma Art (escala 4)"), UBattleFormulas::ReactionWindow(8, 4, 2), 32);
	TestEqual(TEXT("sem beat, sem janela"), UBattleFormulas::ReactionWindow(0, 8, 2), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleRandTest, "JRPG.Battle.Rand", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleRandTest::RunTest(const FString& Parameters)
{
	// O rand() de 15 bits da luta: no intervalo, igual para a mesma semente, e não constante
	FRandomStream A(12345);
	FRandomStream B(12345);
	int32 Min = MAX_int32;
	int32 Max = 0;
	TSet<int32> Seen;
	for (int32 i = 0; i < 2000; ++i)
	{
		const int32 X = UBattleFormulas::Rand15(A);
		const int32 Y = UBattleFormulas::Rand15(B);
		TestEqual(TEXT("mesma semente, mesmo sorteio"), X, Y);
		Min = FMath::Min(Min, X);
		Max = FMath::Max(Max, X);
		Seen.Add(X);
	}
	TestTrue(TEXT("de 0 a 0x7FFF"), Min >= 0 && Max <= 0x7FFF);
	TestTrue(TEXT("espalhado"), Seen.Num() > 1500 && Max > 0x6000 && Min < 0x1000);
	// E um sorteio de ResolveMelee pelo FRandomStream é repetível
	FRandomStream C(7);
	FRandomStream D(7);
	FJRPGMeleeInput In = Swing(300, 120);
	In.Juggle = 1;
	for (int32 i = 0; i < 20; ++i)
	{
		TestEqual(TEXT("mesmo dano"), UBattleFormulas::ResolveMelee(In, C).Damage, UBattleFormulas::ResolveMelee(In, D).Damage);
	}
	return true;
}

// =================================================================================================
// A máquina de estados: a tabela de falhas da Fase 5 e o determinismo
// =================================================================================================

namespace
{
	using FFight = FJRPGBattleResolver;

	const EJRPGArtButton Ar = EJRPGArtButton::Arms;
	const EJRPGArtButton Se = EJRPGArtButton::RaSeru;
	const EJRPGArtButton Hi = EJRPGArtButton::High;
	const EJRPGArtButton Lo = EJRPGArtButton::Low;

	/** Um herói de teste: do jogador 0, time 0, sem equipamento, o gauge cheio. */
	FJRPGCombatant Hero(int32 Slot, FName Key, int32 HP, int32 ATK, int32 SPD, int32 AGL = 280)
	{
		FJRPGCombatant C;
		C.SlotIndex = Slot;
		C.Side = EJRPGBattleSide::Party;
		C.Type = EJRPGCombatantType::Character;
		C.Team = 0;
		C.OwnerPlayer = 0;
		C.Key = Key;
		C.HP = C.MaxHP = HP;
		C.ATK = ATK;
		C.UDF = 50;
		C.LDF = 50;
		C.SPD = SPD;
		C.AGL = AGL;
		C.MaxCommandGauge = C.CommandGauge = AGL;
		C.PieceATK.Init(0, UBattleFormulas::PieceCount);
		C.ButtonCost.Init(30, 4);
		C.MaxAP = 100;
		C.bHasRaSeru = true;
		C.FlinchHigh.Beat = 3;
		C.FlinchLow.Beat = 3;
		return C;
	}

	/** Um monstro de teste: o time 1, a IA, um golpe como o Attack1 do Gimard (beat 7, rate 2, 40 quadros, AGL 28). */
	FJRPGCombatant Foe(int32 Slot, FName Key, int32 HP, int32 ATK, int32 SPD, int32 AGL = 60)
	{
		FJRPGCombatant C;
		C.SlotIndex = Slot;
		C.Side = EJRPGBattleSide::Enemy;
		C.Type = EJRPGCombatantType::Enemy;
		C.Team = 1;
		C.OwnerPlayer = -1;
		C.Key = Key;
		C.HP = C.MaxHP = HP;
		C.ATK = ATK;
		C.UDF = 40;
		C.LDF = 60;
		C.SPD = SPD;
		C.AGL = AGL;
		C.MaxCommandGauge = C.CommandGauge = AGL;
		FJRPGBattleActionEntry& Swing = C.Swings.AddDefaulted_GetRef();
		Swing.ActionIndex = 6;
		Swing.Tag = 0x0D;
		Swing.Power = { 0x0D, 0, 0, 0 };
		Swing.HitFrames = { 7 };
		Swing.AGLCost = 28;
		Swing.Rate = 2;
		Swing.FrameCount = 40;
		Swing.Clip = TEXT("Attack1");
		return C;
	}

	FJRPGBattleCommand Attack(int32 Slot, int32 Target)
	{
		FJRPGBattleCommand Command;
		Command.PlayerIndex = 0;
		Command.Slot = Slot;
		Command.Kind = EJRPGBattleCommandKind::Attack;
		Command.TargetSlot = Target;
		return Command;
	}

	FJRPGBattleCommand ArtsCommand(int32 Slot, int32 Target, const TArray<EJRPGArtButton>& Buttons)
	{
		FJRPGBattleCommand Command = Attack(Slot, Target);
		Command.Kind = EJRPGBattleCommandKind::Arts;
		Command.ArtBytes = UJRPGArtsRules::EncodeArtBytes(Buttons);
		return Command;
	}

	/** Todo herói de jogador que ainda não comandou ataca o inimigo vivo de menor slot. */
	void AttackWithEveryone(FFight& Fight)
	{
		for (const FJRPGCombatant& C : Fight.GetCombatants())
		{
			if (C.bAlive && C.Type != EJRPGCombatantType::Enemy && C.OwnerPlayer >= 0
				&& Fight.GetState().Commands[C.SlotIndex].Kind == EJRPGBattleCommandKind::None)
			{
				Fight.SubmitCommand(Attack(C.SlotIndex, Fight.LowestLivingFoe(C)));
			}
		}
	}

	/** Anda a luta com todo mundo atacando até ela acabar (ou MaxFrames quadros). */
	int32 PlayToTheEnd(FFight& Fight, int32 MaxFrames = 60000)
	{
		int32 Frames = 0;
		while (!Fight.IsFinished() && Frames < MaxFrames)
		{
			if (Fight.GetState().Stage == EJRPGBattleStage::Commands)
			{
				AttackWithEveryone(Fight);
				continue;
			}
			Fight.StepFrame();
			++Frames;
		}
		return Frames;
	}

	/** Anda até a ação do slot acabar (o ActionEnd dele); false se a luta acabou antes. */
	bool PlayUntilActionEnds(FFight& Fight, int32 Slot, int32 MaxFrames = 5000)
	{
		bool bStarted = false;
		for (int32 Frames = 0; Frames < MaxFrames && !Fight.IsFinished(); ++Frames)
		{
			const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline();
			const bool bMine = Timeline && Timeline->SlotIndex == Slot;
			bStarted |= bMine;
			// Acabou quando a dele começou e agora não há ação, ou já é a de outro (a seguinte entra no mesmo quadro)
			if (bStarted && !bMine)
			{
				return true;
			}
			Fight.StepFrame();
		}
		return false;
	}

	int32 CountEvents(const FFight& Fight, EJRPGBattleEventType Type, int32 Slot = INDEX_NONE)
	{
		int32 Count = 0;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			Count += (Event.Type == Type && (Slot == INDEX_NONE || Event.SlotIndex == Slot)) ? 1 : 0;
		}
		return Count;
	}

	const FJRPGBattleEvent* FirstEvent(const FFight& Fight, EJRPGBattleEventType Type, int32 Slot = INDEX_NONE)
	{
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.Type == Type && (Slot == INDEX_NONE || Event.SlotIndex == Slot))
			{
				return &Event;
			}
		}
		return nullptr;
	}

	/** Os slots na ordem em que as ações começaram. */
	TArray<int32> ActionOrder(const FFight& Fight)
	{
		TArray<int32> Order;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.Type == EJRPGBattleEventType::ActionStart)
			{
				Order.Add(Event.SlotIndex);
			}
		}
		return Order;
	}

	bool SameEvents(const TArray<FJRPGBattleEvent>& A, const TArray<FJRPGBattleEvent>& B)
	{
		if (A.Num() != B.Num())
		{
			return false;
		}
		for (int32 i = 0; i < A.Num(); ++i)
		{
			const FJRPGBattleEvent& X = A[i];
			const FJRPGBattleEvent& Y = B[i];
			if (X.Type != Y.Type || X.SlotIndex != Y.SlotIndex || X.TargetSlot != Y.TargetSlot || X.Value != Y.Value
				|| X.ActionIndex != Y.ActionIndex || X.HitIndex != Y.HitIndex || X.Frame != Y.Frame || X.Flags != Y.Flags
				|| X.ArtKey != Y.ArtKey)
			{
				return false;
			}
		}
		return true;
	}

	/** Um DT_Arts de teste, em memória: uma Art Regular de 3 botões, uma que erra o voador e uma de 2 golpes. */
	UDataTable* TestArts()
	{
		UDataTable* Table = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Table->RowStruct = FJRPGArtData::StaticStruct();

		FJRPGArtData Somersault;
		Somersault.Key = TEXT("test_somersault");
		Somersault.Character = TEXT("Vahn");
		Somersault.Kind = EJRPGArtKind::Regular;
		Somersault.Command = { Hi, Lo, Hi };
		Somersault.APGain = 9;
		Somersault.HitPower = { 20 };
		Somersault.HitTarget = { EJRPGArtHitTarget::Upper };
		Table->AddRow(Somersault.Key, Somersault);

		FJRPGArtData Sweep = Somersault;
		Sweep.Key = TEXT("test_sweep");
		Sweep.Command = { Lo, Lo, Lo };
		Sweep.APGain = 12;
		Sweep.HitPower = { 18, 18 };
		Sweep.HitTarget = { EJRPGArtHitTarget::LowerMissesFloating, EJRPGArtHitTarget::LowerMissesFloating };
		Table->AddRow(Sweep.Key, Sweep);
		return Table;
	}

// Os testes ficam dentro do namespace principal (como os das Arts); estes ajudantes só existem aqui.
}

// --- A rodada e a ordem ----------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleRoundTest, "JRPG.Battle.Round", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleRoundTest::RunTest(const FString& Parameters)
{
	// Dois heróis (SPD 100 e 50) contra dois monstros (80 e 20), todos de HP enorme: com os sorteios em 0 a chave é
	// SPD + 1, então a ordem é o herói 0, o monstro 2, o herói 1, o monstro 3
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Hero(1, TEXT("Noa"), 100000, 100, 50), Foe(2, TEXT("a"), 100000, 100, 80), Foe(3, TEXT("b"), 100000, 100, 20) }, 1, false, 0);

	TestEqual(TEXT("a rodada 1 espera os comandos"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Commands);
	TestEqual(TEXT("quem digita é o herói 0"), Fight.GetActiveSlot(), 0);
	TestTrue(TEXT("o primeiro comando"), Fight.SubmitCommand(Attack(0, 2)));
	TestEqual(TEXT("agora o herói 1"), Fight.GetActiveSlot(), 1);
	TestEqual(TEXT("ainda em Commands"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Commands);
	TestTrue(TEXT("o último comando"), Fight.SubmitCommand(Attack(1, 3)));
	TestEqual(TEXT("a execução começou"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Execution);

	// O monstro de AGL 60 e golpe de custo 28 enfileira 2 golpes (28 + 28 <= 60 < 84)
	int32 EnemySteps = 0;
	for (int32 Frames = 0; Frames < 3000 && Fight.GetState().Round == 1; ++Frames)
	{
		if (const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline())
		{
			if (Timeline->SlotIndex == 2 && EnemySteps == 0)
			{
				EnemySteps = Timeline->Steps.Num();
				TestEqual(TEXT("dois golpes na fila do monstro"), Timeline->Hits.Num(), 2);
			}
		}
		Fight.StepFrame();
	}
	TestEqual(TEXT("o monstro enfileirou dois golpes"), EnemySteps, 2);
	TArray<int32> Order = ActionOrder(Fight);
	Order.SetNum(FMath::Min(Order.Num(), 4));
	TestTrue(TEXT("a ordem da rodada 1: pela chave, SPD + 1"), Order == TArray<int32>({ 0, 2, 1, 3 }));
	TestEqual(TEXT("a rodada 2 começou"), Fight.GetState().Round, 2);
	TestEqual(TEXT("a rodada 2 abriu os comandos"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Commands);
	TestEqual(TEXT("dois RoundStart"), CountEvents(Fight, EJRPGBattleEventType::RoundStart), 2);
	// O pool de AGL voltou ao máximo e os comandos foram zerados
	TestEqual(TEXT("o pool do monstro voltou"), Fight.GetCombatants()[2].CommandGauge, 60);
	TestEqual(TEXT("o comando da rodada passada saiu"), (int32)Fight.GetState().Commands[0].Kind, (int32)EJRPGBattleCommandKind::None);
	return true;
}

// --- A tabela de falhas ----------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleCommandOwnerTest, "JRPG.Battle.CommandOwner", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleCommandOwnerTest::RunTest(const FString& Parameters)
{
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	Fight.Begin({ Hero(0, TEXT("Vahn"), 1000, 100, 50), Hero(1, TEXT("Noa"), 1000, 100, 50), Foe(2, TEXT("a"), 1000, 100, 10) }, 1, false, 0);
	FString Why;
	auto Refused = [&](const FJRPGBattleCommand& Command, const TCHAR* What)
	{
		const bool bAccepted = Fight.SubmitCommand(Command, &Why);
		TestFalse(What, bAccepted);
		TestFalse(FString::Printf(TEXT("%s: diz por quê"), What), Why.IsEmpty());
		TestEqual(FString::Printf(TEXT("%s: nada mudou"), What), (int32)Fight.GetState().Commands[Command.Slot >= 0 && Command.Slot < 3 ? Command.Slot : 0].Kind, (int32)EJRPGBattleCommandKind::None);
	};

	// Outro jogador manda no slot 0
	FJRPGBattleCommand Intruder = Attack(0, 2);
	Intruder.PlayerIndex = 1;
	Refused(Intruder, TEXT("o jogador 1 no slot do jogador 0"));
	// Ninguém manda na IA
	FJRPGBattleCommand ForTheMonster = Attack(2, 0);
	Refused(ForTheMonster, TEXT("um comando para o monstro"));
	// O monstro como PlayerIndex -1 (o dono da IA) também não
	FJRPGBattleCommand AsAI = Attack(0, 2);
	AsAI.PlayerIndex = -1;
	Refused(AsAI, TEXT("o dono -1"));
	// Slot que não existe
	FJRPGBattleCommand Nowhere = Attack(9, 2);
	Nowhere.Slot = 9;
	TestFalse(TEXT("slot 9"), Fight.SubmitCommand(Nowhere));
	// Alvo aliado, alvo que não existe
	Refused(Attack(0, 1), TEXT("o alvo é um aliado"));
	Refused(Attack(0, 7), TEXT("o alvo não existe"));
	// Item e Magic são das Fases 7 e 8
	FJRPGBattleCommand Item = Attack(0, 2);
	Item.Kind = EJRPGBattleCommandKind::Item;
	Refused(Item, TEXT("Item"));
	FJRPGBattleCommand Magic = Attack(0, 2);
	Magic.Kind = EJRPGBattleCommandKind::Magic;
	Refused(Magic, TEXT("Magic"));
	// Bytes que não são botões, vazios, cadeia demais, e mais cara que o gauge
	FJRPGBattleCommand BadBytes = ArtsCommand(0, 2, { Hi });
	BadBytes.ArtBytes = { 9 };
	Refused(BadBytes, TEXT("byte que não é botão"));
	FJRPGBattleCommand Empty = ArtsCommand(0, 2, {});
	Refused(Empty, TEXT("cadeia vazia"));
	FJRPGBattleCommand TooLong = ArtsCommand(0, 2, TArray<EJRPGArtButton>());
	TooLong.ArtBytes.Init(0, 17);
	Refused(TooLong, TEXT("17 botões"));
	FJRPGBattleCommand TooExpensive = ArtsCommand(1, 2, { Ar, Ar, Ar, Ar, Ar, Ar, Ar, Ar, Ar, Ar });   // 300 > o gauge de 280
	Refused(TooExpensive, TEXT("mais caro que o gauge"));

	// Nada disso gastou a vez de ninguém: o dono ainda comanda, e o comando de verdade passa
	TestEqual(TEXT("a rodada segue em Commands"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Commands);
	TestTrue(TEXT("o dono comanda"), Fight.SubmitCommand(Attack(0, 2)));
	// Durante a execução não se comanda
	TestTrue(TEXT("o último comando"), Fight.SubmitCommand(Attack(1, 2)));
	TestEqual(TEXT("em Execution"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Execution);
	TestFalse(TEXT("comando fora de Commands"), Fight.SubmitCommand(Attack(0, 2), &Why));

	// O input: dono, vivo e carimbo que existe
	FJRPGBattleInput Input;
	Input.PlayerIndex = 0;
	Input.Slot = 0;
	Input.Frame = 0;
	TestTrue(TEXT("o parry do dono"), Fight.SubmitInput(Input));
	Input.PlayerIndex = 1;
	TestFalse(TEXT("o parry do jogador errado"), Fight.SubmitInput(Input));
	Input.PlayerIndex = 0;
	Input.Frame = Fight.GetState().Frame + 5;
	TestFalse(TEXT("um carimbo do futuro"), Fight.SubmitInput(Input));
	Input.Frame = 0;
	Input.Slot = 2;
	TestFalse(TEXT("o parry do monstro"), Fight.SubmitInput(Input));
	TestEqual(TEXT("só o aceito ficou"), Fight.GetState().Inputs.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleRetargetTest, "JRPG.Battle.Retarget", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleRetargetTest::RunTest(const FString& Parameters)
{
	// O alvo cai antes da ação: o herói mais lento é re-apontado para o inimigo vivo de menor slot
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		// O herói 0 (rápido) mata o monstro 2 (HP 1); o herói 1 mirava o 2 e passa a mirar o 3
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 500, 100), Hero(1, TEXT("Noa"), 100000, 500, 50), Foe(2, TEXT("a"), 1, 10, 1), Foe(3, TEXT("b"), 100000, 10, 1) }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 2));
		Fight.SubmitCommand(Attack(1, 2));
		for (int32 Frames = 0; Frames < 600 && CountEvents(Fight, EJRPGBattleEventType::ActionStart, 1) == 0; ++Frames)
		{
			Fight.StepFrame();
		}
		const FJRPGBattleEvent* Second = FirstEvent(Fight, EJRPGBattleEventType::ActionStart, 1);
		if (TestNotNull(TEXT("o herói 1 agiu"), Second))
		{
			TestEqual(TEXT("re-apontado para o inimigo vivo de menor slot"), Second->TargetSlot, 3);
		}
		TestEqual(TEXT("o primeiro matou o 2"), CountEvents(Fight, EJRPGBattleEventType::Death, 2), 1);
	}

	// Um monstro sorteia outro herói vivo: nunca o que já caiu
	for (int32 Seed = 1; Seed <= 40; ++Seed)
	{
		FFight Fight;
		// Os monstros são rápidos e batem forte; o herói 0 (HP 1) cai no primeiro golpe que o sortear
		Fight.Begin({ Hero(0, TEXT("Vahn"), 1, 100, 1), Hero(1, TEXT("Noa"), 100000, 100, 1), Foe(2, TEXT("a"), 100000, 5000, 1000), Foe(3, TEXT("b"), 100000, 5000, 500) }, Seed, false, 0);
		// Cada ação gasta uns 66..200 quadros (a reação do alvo, a faixa Done, o passo até a próxima): o teto tem folga para a luta
		// chegar ao fim em qualquer semente, senão "o herói 0 caiu" dependeria dela
		PlayToTheEnd(Fight, 12000);
		TSet<int32> Dead;
		int32 ActionsAfterAFall = 0;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.Type == EJRPGBattleEventType::Death)
			{
				Dead.Add(Event.SlotIndex);
			}
			else if (Event.Type == EJRPGBattleEventType::ActionStart && Event.SlotIndex >= 2 && Dead.Num() > 0)
			{
				++ActionsAfterAFall;
				TestFalse(FString::Printf(TEXT("semente %d: ninguém mira quem já caiu"), Seed), Dead.Contains(Event.TargetSlot));
			}
		}
		TestTrue(TEXT("o herói 0 caiu e a luta seguiu"), Dead.Contains(0));
	}

	// Nenhum herói vivo para ser alvo: a luta acaba (Derrota) e o monstro seguinte não age
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.Begin({ Hero(0, TEXT("Vahn"), 1, 100, 1), Foe(1, TEXT("a"), 100000, 5000, 1000), Foe(2, TEXT("b"), 100000, 5000, 500) }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		for (int32 Frames = 0; Frames < 2000 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestTrue(TEXT("a luta acabou"), Fight.IsFinished());
		TestEqual(TEXT("Derrota"), (int32)Fight.GetResult(), (int32)EJRPGBattleResult::Defeat);
		TestEqual(TEXT("o segundo monstro não agiu"), CountEvents(Fight, EJRPGBattleEventType::ActionStart, 2), 0);
		TestEqual(TEXT("o herói não chegou a agir"), CountEvents(Fight, EJRPGBattleEventType::ActionStart, 0), 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleAttackerDiesTest, "JRPG.Battle.AttackerDies", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleAttackerDiesTest::RunTest(const FString& Parameters)
{
	// O atacante cai antes da vez dele: o comando é descartado e nada acontece com ele
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	Fight.Begin({ Hero(0, TEXT("Vahn"), 1, 100, 1), Hero(1, TEXT("Noa"), 100000, 100, 5), Foe(2, TEXT("a"), 100000, 5000, 1000) }, 1, false, 0);
	Fight.SubmitCommand(Attack(0, 2));
	Fight.SubmitCommand(Attack(1, 2));
	for (int32 Frames = 0; Frames < 3000 && Fight.GetState().Round == 1; ++Frames)
	{
		Fight.StepFrame();
	}
	TestEqual(TEXT("o herói 0 caiu"), Fight.GetCombatants()[0].bAlive, false);
	TestEqual(TEXT("o comando dele foi descartado"), CountEvents(Fight, EJRPGBattleEventType::ActionStart, 0), 0);
	TestEqual(TEXT("o outro herói agiu"), CountEvents(Fight, EJRPGBattleEventType::ActionStart, 1), 1);
	TestEqual(TEXT("o monstro agiu na rodada"), CountEvents(Fight, EJRPGBattleEventType::ActionStart, 2), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleTiesTest, "JRPG.Battle.Ties", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleTiesTest::RunTest(const FString& Parameters)
{
	// SPD 0 em todos: a chave é 1 para todo mundo, e a ordem sai inteira do desempate sorteado do Rng da luta
	auto FirstRound = [](int32 Seed)
	{
		FFight Fight;
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 10, 0), Hero(1, TEXT("Noa"), 100000, 10, 0), Foe(2, TEXT("a"), 100000, 10, 0), Foe(3, TEXT("b"), 100000, 10, 0) }, Seed, false, 0);
		Fight.SubmitCommand(Attack(0, 2));
		Fight.SubmitCommand(Attack(1, 2));
		for (int32 Frames = 0; Frames < 3000 && Fight.GetState().Round == 1; ++Frames)
		{
			Fight.StepFrame();
		}
		TArray<int32> Order = ActionOrder(Fight);
		Order.SetNum(FMath::Min(Order.Num(), 4));
		return Order;
	};

	TSet<FString> Distinct;
	for (int32 Seed = 1; Seed <= 40; ++Seed)
	{
		const TArray<int32> A = FirstRound(Seed);
		const TArray<int32> B = FirstRound(Seed);
		TestTrue(FString::Printf(TEXT("semente %d: a mesma ordem toda vez"), Seed), A == B);
		TestEqual(TEXT("os quatro agem"), A.Num(), 4);
		TArray<int32> Sorted = A;
		Sorted.Sort();
		TestTrue(TEXT("cada um uma vez"), Sorted == TArray<int32>({ 0, 1, 2, 3 }));
		FString Key;
		for (const int32 Slot : A) { Key += FString::FromInt(Slot); }
		Distinct.Add(Key);
	}
	TestTrue(TEXT("o desempate de fato varia com a semente"), Distinct.Num() > 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleKernelWiringTest, "JRPG.Battle.KernelWiring", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleKernelWiringTest::RunTest(const FString& Parameters)
{
	// O ATK do herói é o BASE; o golpe dobra a peça do papel dele, pela metade (Arms a arma, High/Low o calçado). Com
	// todos os sorteios em 0 o dano sai igual ao do núcleo isolado, golpe por golpe
	auto FirstDamage = [](const TArray<EJRPGArtButton>& Buttons)
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 2560, 100, 50);
		// Weapon 98, Ra-Seru 100, Shoes 86, Body 4, Head 0
		Vahn.PieceATK = { 98, 100, 86, 4, 0 };
		FJRPGCombatant Dummy = Foe(1, TEXT("dummy"), 1000000, 10, 1);
		Dummy.UDF = 40;
		Dummy.LDF = 60;
		Fight.Begin({ Vahn, Dummy }, 1, false, 0);
		Fight.SubmitCommand(Buttons.Num() == 1 && Buttons[0] == Ar ? Attack(0, 1) : ArtsCommand(0, 1, Buttons));
		PlayUntilActionEnds(Fight, 0);
		const FJRPGBattleEvent* Hit = FirstEvent(Fight, EJRPGBattleEventType::Damage, 0);
		return Hit ? Hit->Value : -1;
	};

	// O Attack é o Arms: ATK base 100 + (98 >> 1) = 149 contra a UDF 40, poder 20, juggle 1
	FJRPGMeleeInput Expected;
	Expected.BaseOffense = 149;
	Expected.AttackerHP = 2560;
	Expected.DefenderDefense = 40;
	Expected.PowerByte = 0x18;
	Expected.Juggle = 1;
	FSequenceDraw Zero({ 0 });
	const int32 ArmsDamage = UBattleFormulas::ResolveMelee(Expected, [&Zero]() { return Zero(); }).Damage;
	TestEqual(TEXT("Attack = o botão Arms, com a metade da arma"), FirstDamage({ Ar }), ArmsDamage);
	TestEqual(TEXT("o número do cálculo à mão"), ArmsDamage, 158);

	// High: o calçado (86 >> 1 = 43) contra a UDF; Low: o calçado contra a LDF 60 (byte 0x13, o chute baixo do calçado
	// padrão: poder 20 e LDF como o 0x1D, só que erra o voador)
	Expected.BaseOffense = 143;
	FSequenceDraw ZeroHigh({ 0 });
	TestEqual(TEXT("High = a metade do calçado, UDF"), FirstDamage({ Hi }),
		UBattleFormulas::ResolveMelee(Expected, [&ZeroHigh]() { return ZeroHigh(); }).Damage);
	Expected.PowerByte = UBattleFormulas::SwingRestrictedLowByte;
	Expected.DefenderDefense = 60;
	FSequenceDraw ZeroLow({ 0 });
	TestEqual(TEXT("Low = a metade do calçado, LDF"), FirstDamage({ Lo }),
		UBattleFormulas::ResolveMelee(Expected, [&ZeroLow]() { return ZeroLow(); }).Damage);

	// O Ra-Seru dobra o tier: 100 + (100 >> 1) = 150
	Expected.BaseOffense = 150;
	Expected.PowerByte = 0x18;
	Expected.DefenderDefense = 40;
	FSequenceDraw ZeroSeru({ 0 });
	TestEqual(TEXT("Ra-Seru = a metade do tier"), FirstDamage({ Se }),
		UBattleFormulas::ResolveMelee(Expected, [&ZeroSeru]() { return ZeroSeru(); }).Damage);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleComboTest, "JRPG.Battle.Combo", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleComboTest::RunTest(const FString& Parameters)
{
	// O último inimigo cai no meio da combo: a cadeia INTEIRA ainda bate (o original só testa a vitória no fim da ação, e
	// escreve o total do combo no último golpe), o HP não passa de 0, a queda vem no último golpe e a vitória quando a ação acaba
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 500, 100), Foe(1, TEXT("a"), 1, 10, 1) }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Ar, Ar, Ar, Ar }));   // quatro golpes de Arms
		for (int32 Frames = 0; Frames < 2000 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestEqual(TEXT("os quatro golpes resolveram"), CountEvents(Fight, EJRPGBattleEventType::Damage), 4);
		TestEqual(TEXT("o inimigo caiu uma vez"), CountEvents(Fight, EJRPGBattleEventType::Death, 1), 1);
		TestEqual(TEXT("com o HP em 0, não abaixo"), Fight.GetCombatants()[1].HP, 0);
		TestTrue(TEXT("a luta acabou"), Fight.IsFinished());
		TestEqual(TEXT("Vitória"), (int32)Fight.GetResult(), (int32)EJRPGBattleResult::Victory);
		TestEqual(TEXT("a ação terminou"), CountEvents(Fight, EJRPGBattleEventType::ActionEnd, 0), 1);
		const FJRPGBattleEvent* End = FirstEvent(Fight, EJRPGBattleEventType::ActionEnd, 0);
		const FJRPGBattleEvent* Death = FirstEvent(Fight, EJRPGBattleEventType::Death, 1);
		TestTrue(TEXT("o ActionEnd depois do Death"), End && Death && End->Frame >= Death->Frame);
		// A queda vem junto do último golpe, não do que cruzou o 0
		int32 LastHitFrame = -1;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.Type == EJRPGBattleEventType::Damage)
			{
				LastHitFrame = Event.Frame;
			}
		}
		TestTrue(TEXT("o Death no quadro do último golpe"), Death && Death->Frame == LastHitFrame);
	}

	// A combo de Arms contra um monstro que reage: o juggle sobe golpe a golpe (poder 20, sorteios em 0)
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 2560, 100, 100);
		FJRPGCombatant Dummy = Foe(1, TEXT("dummy"), 1000000, 10, 1);
		Dummy.FlinchHigh.Beat = 40;   // 40 * 32 / 8 = 160 quadros de janela
		Dummy.FlinchHigh.Rate = 1;
		Dummy.FlinchLow = Dummy.FlinchHigh;
		Fight.Begin({ Vahn, Dummy }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Ar, Ar, Ar }));
		PlayUntilActionEnds(Fight, 0);
		TArray<int32> Damages;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.Type == EJRPGBattleEventType::Damage && Event.SlotIndex == 0)
			{
				Damages.Add(Event.Value);
			}
		}
		if (TestEqual(TEXT("três golpes"), Damages.Num(), 3))
		{
			for (int32 Juggle = 1; Juggle <= 3; ++Juggle)
			{
				FJRPGMeleeInput In;
				In.BaseOffense = 100;
				In.AttackerHP = 2560;
				In.DefenderDefense = 40;
				In.PowerByte = 0x18;
				In.Juggle = Juggle;
				FSequenceDraw Zero({ 0 });
				TestEqual(FString::Printf(TEXT("o golpe %d com juggle %d"), Juggle, Juggle), Damages[Juggle - 1],
					UBattleFormulas::ResolveMelee(In, [&Zero]() { return Zero(); }).Damage);
			}
			TestTrue(TEXT("cada golpe da combo bate mais que o anterior"), Damages[0] < Damages[1] && Damages[1] < Damages[2]);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleKnockdownTest, "JRPG.Battle.Knockdown", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleKnockdownTest::RunTest(const FString& Parameters)
{
	// Quatro golpes de Arms contra um monstro que levanta (tem o clip de levantar): o ¼ do HP máximo passa no 2º golpe, mas o
	// knockdown é decidido só no golpe que escreve o total do combo, o último que conecta (o original soma o combo e decide
	// uma vez; RE: FUN_801EC3E4 0x801EE380..0x801EE3B4). Os de antes só dão o flinch
	auto Play = [](int32 MaxHP, TArray<int32>& OutDamages, TArray<int32>& OutFlags, int32& OutHP)
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Hero0 = Hero(0, TEXT("Vahn"), 2560, 500, 100);
		FJRPGCombatant Dummy = Foe(1, TEXT("dummy"), MaxHP, 10, 1);
		Dummy.bHasGetUp = true;
		Fight.Begin({ Hero0, Dummy }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Ar, Ar, Ar, Ar }));
		PlayUntilActionEnds(Fight, 0);
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.Type == EJRPGBattleEventType::Damage && Event.SlotIndex == 0)
			{
				OutDamages.Add(Event.Value);
				OutFlags.Add(Event.Flags);
			}
		}
		OutHP = Fight.GetCombatants()[1].HP;
	};

	// Primeiro com HP enorme, só para medir o dano de cada golpe (os sorteios são fixos)
	TArray<int32> Measure;
	TArray<int32> Ignored;
	int32 IgnoredHP = 0;
	Play(100000000, Measure, Ignored, IgnoredHP);
	if (!TestEqual(TEXT("quatro golpes"), Measure.Num(), 4))
	{
		return false;
	}
	// O ¼ fica entre o 1º golpe e os dois primeiros juntos: o 2º passaria do ¼ pela regra antiga
	const int32 MaxHP = 4 * (Measure[0] + Measure[1] / 2);
	TArray<int32> Damages;
	TArray<int32> Flags;
	int32 HP = 0;
	Play(MaxHP, Damages, Flags, HP);
	if (TestEqual(TEXT("os mesmos quatro golpes"), Damages.Num(), 4))
	{
		TestTrue(TEXT("depois do 2º golpe o combo passa de ¼"), Damages[0] + Damages[1] > (MaxHP >> 2));
		TestTrue(TEXT("o monstro sobrevive"), HP > 0);
		for (int32 i = 0; i < 3; ++i)
		{
			TestEqual(FString::Printf(TEXT("o golpe %d só dá o flinch"), i + 1), Flags[i] & FJRPGBattleEventFlag::Knockdown, 0);
		}
		TestTrue(TEXT("o último golpe derruba (o combo passou de ¼)"), (Flags[3] & FJRPGBattleEventFlag::Knockdown) != 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleTargetFallsTest, "JRPG.Battle.TargetFalls", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleTargetFallsTest::RunTest(const FString& Parameters)
{
	// O alvo chega a 0 no 1º golpe de uma cadeia de 4 e sobra outro inimigo: nada é cortado nem re-apontado (o original fixa o
	// alvo no começo da ação e escreve o total do combo no último golpe). Os quatro golpes resolvem no mesmo alvo, o HP fica
	// em 0, o excesso se perde (nenhum golpe vai para o outro inimigo), a queda vem no último golpe e o resumo da combo traz
	// os 4 golpes e o dano de todos somado, inclusive o excesso
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 500, 100), Foe(1, TEXT("a"), 1, 10, 1), Foe(2, TEXT("b"), 1000000, 10, 1) }, 1, false, 0);
	Fight.SubmitCommand(ArtsCommand(0, 1, { Ar, Ar, Ar, Ar }));
	PlayUntilActionEnds(Fight, 0);

	TArray<const FJRPGBattleEvent*> Hits;
	int32 Sum = 0;
	for (const FJRPGBattleEvent& Event : Fight.GetEvents())
	{
		if (Event.Type == EJRPGBattleEventType::Damage && Event.SlotIndex == 0)
		{
			Hits.Add(&Event);
			Sum += Event.Value;
		}
	}
	if (!TestEqual(TEXT("os quatro golpes resolveram"), Hits.Num(), 4))
	{
		return false;
	}
	for (const FJRPGBattleEvent* Hit : Hits)
	{
		TestEqual(TEXT("todos no alvo original"), Hit->TargetSlot, 1);
	}
	TestEqual(TEXT("o alvo caiu uma vez"), CountEvents(Fight, EJRPGBattleEventType::Death, 1), 1);
	const FJRPGBattleEvent* Death = FirstEvent(Fight, EJRPGBattleEventType::Death, 1);
	TestTrue(TEXT("a queda no quadro do último golpe"), Death && Death->Frame == Hits.Last()->Frame);
	TestEqual(TEXT("os golpes de antes só dão flinch"), Hits[0]->Flags & FJRPGBattleEventFlag::Knockdown, 0);
	TestTrue(TEXT("o último derruba"), (Hits.Last()->Flags & FJRPGBattleEventFlag::Knockdown) != 0);
	TestEqual(TEXT("o HP do alvo não passa de 0"), Fight.GetCombatants()[1].HP, 0);
	TestTrue(TEXT("o dano rolado passa do HP (o excesso é jogado fora)"), Sum > 1);
	TestEqual(TEXT("o outro inimigo está intacto"), Fight.GetCombatants()[2].HP, Fight.GetCombatants()[2].MaxHP);

	// A timeline não foi cortada
	const FJRPGActionTimeline* Whole = Fight.FindTimeline(0);
	if (TestNotNull(TEXT("a timeline da ação"), Whole))
	{
		TestEqual(TEXT("os quatro golpes seguem nela"), Whole->Hits.Num(), 4);
		TestEqual(TEXT("e os quatro passos"), Whole->Steps.Num(), 4);
	}

	// O resumo: quantos golpes e o dano de todos
	const FJRPGBattleEvent* Summary = FirstEvent(Fight, EJRPGBattleEventType::ComboTotal, 0);
	if (TestNotNull(TEXT("o resumo da combo"), Summary))
	{
		TestEqual(TEXT("no alvo"), Summary->TargetSlot, 1);
		TestEqual(TEXT("quatro golpes"), Summary->Count, 4);
		TestEqual(TEXT("o dano de todos somado, inclusive o excesso"), Summary->Value, Sum);
		const FJRPGBattleEvent* End = FirstEvent(Fight, EJRPGBattleEventType::ActionEnd, 0);
		TestTrue(TEXT("antes do ActionEnd"), End && Summary->Frame <= End->Frame);
	}
	TestFalse(TEXT("a luta segue (sobrou um inimigo)"), Fight.IsFinished());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleHeroSwingsTest, "JRPG.Battle.HeroSwings", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleHeroSwingsTest::RunTest(const FString& Parameters)
{
	// A DT_HeroSwings de teste (os números são os do disco para o Gala): o padrão de cada botão, as War God Boots (chute
	// baixo 0x1D / alto 0x18), a Survival Knife (custo 42) e o tier 4 do Ra-Seru (dois golpes)
	UDataTable* Table = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
	Table->RowStruct = FJRPGHeroSwingData::StaticStruct();
	Table->AddToRoot();
	static const TCHAR* const ButtonNames[4] = { TEXT("Arms"), TEXT("RaSeru"), TEXT("High"), TEXT("Low") };
	auto AddRow = [&](const TCHAR* Item, EJRPGArtButton Button, const TArray<int32>& Bytes, const TArray<int32>& Beats, int32 Cost)
	{
		FJRPGHeroSwingData Row;
		Row.Character = TEXT("Gala");
		Row.Item = Item;
		Row.Button = Button;
		Row.PowerBytes = Bytes;
		Row.HitBeats = Beats;
		Row.Rate = 2;
		Row.Cost = Cost;
		Table->AddRow(FName(*FString::Printf(TEXT("Gala_%s_%s"), Item, ButtonNames[static_cast<int32>(Button)])), Row);
	};
	AddRow(TEXT("default"), Ar, { 0x18 }, { 9 }, 30);
	AddRow(TEXT("default"), Se, { 0x18 }, { 9 }, 30);
	AddRow(TEXT("default"), Hi, { 0x0E }, { 9 }, 30);
	AddRow(TEXT("default"), Lo, { 0x13 }, { 5 }, 30);
	AddRow(TEXT("war_god_boots"), Lo, { 0x1D }, { 9 }, 30);
	AddRow(TEXT("war_god_boots"), Hi, { 0x18 }, { 10 }, 30);
	AddRow(TEXT("survival_knife"), Ar, { 0x17 }, { 7 }, 42);
	AddRow(TEXT("seru_4"), Se, { 0x18, 0x16 }, { 4, 14 }, 30);

	// Equipado: a arma, o calçado e o tier do Ra-Seru mandam; o resto é o padrão
	FJRPGCombatant Equipped;
	Equipped.Key = TEXT("Gala");
	Equipped.ButtonCost.Init(30, 4);
	UBattleSubsystem::ApplyHeroSwings(Equipped, Table, TEXT("survival_knife"), TEXT("war_god_boots"), 4);
	if (TestEqual(TEXT("um byte por botão"), Equipped.SwingBytes.Num(), 4))
	{
		TestEqual(TEXT("Arms: a Survival Knife"), Equipped.SwingBytes[0], 0x17);
		TestEqual(TEXT("Ra-Seru: o tier 4"), Equipped.SwingBytes[1], 0x18);
		TestEqual(TEXT("High: as War God Boots"), Equipped.SwingBytes[2], 0x18);
		TestEqual(TEXT("Low: as War God Boots"), Equipped.SwingBytes[3], 0x1D);
	}
	TestEqual(TEXT("o custo do Arms é o da Survival Knife"), Equipped.ButtonCost[0], 42);
	TestEqual(TEXT("os outros custam 30"), Equipped.ButtonCost[3], 30);
	if (TestEqual(TEXT("um perfil por botão"), Equipped.SwingProfiles.Num(), 4))
	{
		TestEqual(TEXT("o tier 4 tem dois golpes"), Equipped.SwingProfiles[1].PowerBytes.Num(), 2);
		TestTrue(TEXT("e os dois quadros"), Equipped.SwingProfiles[1].Beats == TArray<int32>({ 4, 14 }));
		TestEqual(TEXT("o rate"), Equipped.SwingProfiles[1].Rate, 2);
	}

	// Nada equipado, ou um item que a tabela não traz: a linha padrão do botão; o custo de um item sem linha fica como estava
	FJRPGCombatant Bare;
	Bare.Key = TEXT("Gala");
	Bare.ButtonCost.Init(30, 4);
	UBattleSubsystem::ApplyHeroSwings(Bare, Table, NAME_None, NAME_None, 1);
	TestEqual(TEXT("sem calçado, o chute baixo restrito"), Bare.SwingBytes[3], 0x13);
	TestEqual(TEXT("sem calçado, o alto restrito"), Bare.SwingBytes[2], 0x0E);
	FJRPGCombatant Unknown;
	Unknown.Key = TEXT("Gala");
	Unknown.ButtonCost = { 54, 30, 30, 30 };
	UBattleSubsystem::ApplyHeroSwings(Unknown, Table, TEXT("mace"), TEXT("mystery_boots"), 1);
	TestEqual(TEXT("calçado desconhecido: o padrão"), Unknown.SwingBytes[3], 0x13);
	TestEqual(TEXT("arma desconhecida: o byte padrão"), Unknown.SwingBytes[0], 0x18);
	TestEqual(TEXT("e o custo que já estava"), Unknown.ButtonCost[0], 54);
	// Sem a tabela nada muda
	FJRPGCombatant Untouched;
	Untouched.Key = TEXT("Gala");
	UBattleSubsystem::ApplyHeroSwings(Untouched, nullptr, TEXT("survival_knife"), TEXT("war_god_boots"), 4);
	TestTrue(TEXT("sem tabela, sem bytes"), Untouched.SwingBytes.IsEmpty() && Untouched.SwingProfiles.IsEmpty());

	// Na luta: o calçado muda o byte do chute baixo (as War God Boots alcançam o voador, o padrão erra)
	auto KickAtFlier = [&](bool bBoots, int32& OutDamage, int32& OutMiss)
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Gala = Hero(0, TEXT("Gala"), 100000, 100, 100);
		if (bBoots)
		{
			UBattleSubsystem::ApplyHeroSwings(Gala, Table, NAME_None, TEXT("war_god_boots"), 1);
		}
		FJRPGCombatant Flier = Foe(1, TEXT("flier"), 1000000, 10, 1);
		Flier.TargetClass = 2;
		Fight.Begin({ Gala, Flier }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Lo }));
		PlayUntilActionEnds(Fight, 0);
		OutDamage = CountEvents(Fight, EJRPGBattleEventType::Damage, 0);
		OutMiss = CountEvents(Fight, EJRPGBattleEventType::Miss, 0);
	};
	int32 Damage = 0;
	int32 Miss = 0;
	KickAtFlier(true, Damage, Miss);
	TestTrue(TEXT("War God Boots: o chute baixo acerta o voador"), Damage == 1 && Miss == 0);
	KickAtFlier(false, Damage, Miss);
	TestTrue(TEXT("padrão: o chute baixo erra o voador"), Damage == 0 && Miss == 1);

	// O quadro do golpe vem do beat: beat 9 no rate 2 = 2 * (9 - 1) = 16 quadros lógicos (o padrão seria 12)
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Gala = Hero(0, TEXT("Gala"), 100000, 100, 100);
		UBattleSubsystem::ApplyHeroSwings(Gala, Table, NAME_None, NAME_None, 1);
		Fight.Begin({ Gala, Foe(1, TEXT("a"), 1000000, 10, 1) }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline();
		if (TestNotNull(TEXT("a ação começou"), Timeline) && TestEqual(TEXT("um golpe"), Timeline->Hits.Num(), 1))
		{
			TestEqual(TEXT("que são 16"), UBattleFormulas::HitStepForBeat(9, 8, 2), 16);
			TestEqual(TEXT("o golpe no quadro do beat"), Timeline->Hits[0].Frame, Fight.Defaults.LeadFrames + 16);
			TestFalse(TEXT("não é quadro padrão"), Timeline->bUsedDefaults);
		}
	}

	// O tier de dois golpes: dois golpes no mesmo passo, cada um no quadro do beat dele e com o byte dele
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Gala = Hero(0, TEXT("Gala"), 100000, 100, 100);
		UBattleSubsystem::ApplyHeroSwings(Gala, Table, NAME_None, NAME_None, 4);
		Fight.Begin({ Gala, Foe(1, TEXT("a"), 1000000, 10, 1) }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Se }));
		const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline();
		if (TestNotNull(TEXT("a ação começou"), Timeline) && TestEqual(TEXT("dois golpes"), Timeline->Hits.Num(), 2))
		{
			TestEqual(TEXT("o 1º no beat 4"), Timeline->Hits[0].Frame, Fight.Defaults.LeadFrames + 6);
			TestEqual(TEXT("o 2º no beat 14"), Timeline->Hits[1].Frame, Fight.Defaults.LeadFrames + 26);
			TestEqual(TEXT("o byte do 1º"), Timeline->Hits[0].PowerByte, 0x18);
			TestEqual(TEXT("o byte do 2º"), Timeline->Hits[1].PowerByte, 0x16);
			TestTrue(TEXT("os dois no mesmo passo"), Timeline->Hits[0].StepIndex == Timeline->Hits[1].StepIndex);
		}
	}

	// Sem perfil (a tabela não veio): exatamente como antes, o quadro padrão
	{
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.RandOverride = []() { return 0; };
		Fight.Begin({ Hero(0, TEXT("Gala"), 100000, 100, 100), Foe(1, TEXT("a"), 1000000, 10, 1) }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline();
		if (TestNotNull(TEXT("a ação começou"), Timeline) && TestEqual(TEXT("um golpe"), Timeline->Hits.Num(), 1))
		{
			TestEqual(TEXT("o quadro padrão"), Timeline->Hits[0].Frame, Fight.Defaults.LeadFrames + Fight.Defaults.SwingHitFrame);
			TestTrue(TEXT("marcado como padrão"), Timeline->bUsedDefaults);
		}
	}
	Table->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleFallbackTest, "JRPG.Battle.Fallback", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleFallbackTest::RunTest(const FString& Parameters)
{
	// Sem clip nenhum (o provedor é nulo): os quadros padrão por tipo, e a luta anda
	FFight Fight;
	Fight.bLogFallbacks = false;
	Fight.RandOverride = []() { return 0; };
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Foe(1, TEXT("a"), 1000000, 10, 1) }, 1, false, 0);
	Fight.SubmitCommand(Attack(0, 1));
	const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline();
	if (!TestNotNull(TEXT("a ação começou"), Timeline))
	{
		return false;
	}
	TestTrue(TEXT("marcada como quadros padrão"), Timeline->bUsedDefaults);
	const FJRPGTimelineDefaults& D = Fight.Defaults;
	TestEqual(TEXT("o golpe cai no quadro do padrão"), Timeline->Hits.Num() == 1 ? Timeline->Hits[0].Frame : -1, D.LeadFrames + D.SwingHitFrame);
	TestEqual(TEXT("a ação dura o padrão (sem cauda: o original acaba no fim do último clip)"), Timeline->TotalFrames, D.LeadFrames + D.SwingFrames + D.TailFrames);
	TestEqual(TEXT("a cauda padrão é 0"), D.TailFrames, 0);
	PlayUntilActionEnds(Fight, 0);
	const FJRPGBattleEvent* Hit = FirstEvent(Fight, EJRPGBattleEventType::Damage, 0);
	if (TestNotNull(TEXT("o golpe resolveu"), Hit))
	{
		TestEqual(TEXT("exatamente no quadro dele"), Hit->Frame - FirstEvent(Fight, EJRPGBattleEventType::ActionStart, 0)->Frame, D.LeadFrames + D.SwingHitFrame);
	}

	// O provedor de clips: os marcadores lidos como dado mandam no quadro do golpe
	FFight WithClips;
	WithClips.RandOverride = []() { return 0; };
	WithClips.ClipTiming = [](FName, const FJRPGClipQuery& Query, FJRPGClipTiming& Out) -> bool
	{
		Out.Frames = 60;
		if (Query.ExpectedHits == 1) { Out.HitFrames = { 25 }; }
		return true;
	};
	WithClips.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Foe(1, TEXT("a"), 1000000, 10, 1) }, 1, false, 0);
	WithClips.SubmitCommand(Attack(0, 1));
	const FJRPGActionTimeline* Read = WithClips.GetActiveTimeline();
	if (TestNotNull(TEXT("com o provedor"), Read))
	{
		TestEqual(TEXT("o golpe no quadro do marcador"), Read->Hits[0].Frame, WithClips.Defaults.LeadFrames + 25);
		TestFalse(TEXT("sem quadros padrão"), Read->bUsedDefaults);
	}

	// Um monstro sem nenhuma linha de golpe luta com o golpe padrão (e o log diz); o poder é o 0x0D
	FFight NoSwing;
	NoSwing.bLogFallbacks = false;
	NoSwing.RandOverride = []() { return 0; };
	FJRPGCombatant Bare = Foe(1, TEXT("bare"), 1000000, 10, 1000);
	Bare.Swings.Reset();
	NoSwing.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 1), Bare }, 1, false, 0);
	NoSwing.SubmitCommand(Attack(0, 1));
	for (int32 Frames = 0; Frames < 400 && CountEvents(NoSwing, EJRPGBattleEventType::Damage, 1) == 0; ++Frames)
	{
		NoSwing.StepFrame();
	}
	TestEqual(TEXT("o monstro sem golpe bateu mesmo assim"), CountEvents(NoSwing, EJRPGBattleEventType::Damage, 1), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleBeatBeyondClipTest, "JRPG.Battle.BeatBeyondClip", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleBeatBeyondClipTest::RunTest(const FString& Parameters)
{
	// Um beat além do último quadro do clip nunca dispara no original (koru_05 em 200, rogue_05 em 255): a ação toca o
	// clip e não causa dano, e o clip NÃO é esticado até o beat
	FFight Fight;
	Fight.bLogFallbacks = false;
	Fight.RandOverride = []() { return 0; };
	FJRPGCombatant Boss = Foe(1, TEXT("boss"), 1000000, 100, 1000, 28);   // SPD alto: age primeiro; o pool paga um golpe só
	Boss.Swings[0].HitFrames = { 200 };   // o clip tem 40 quadros
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 1), Boss }, 1, false, 0);
	Fight.SubmitCommand(Attack(0, 1));
	const FJRPGActionTimeline* Active = Fight.GetActiveTimeline();
	if (!TestNotNull(TEXT("o monstro agiu primeiro"), Active) || !TestEqual(TEXT("e é o dele"), Active->SlotIndex, 1))
	{
		return false;
	}
	const FJRPGActionTimeline Timeline = *Active;
	TestEqual(TEXT("nenhum golpe"), Timeline.Hits.Num(), 0);
	TestEqual(TEXT("o passo dura o clip (40 quadros, rate 2)"), Timeline.Steps.Num() == 1 ? Timeline.Steps[0].EndFrame - Timeline.Steps[0].StartFrame : -1,
		UBattleFormulas::ClipFramesToSteps(40, UBattleFormulas::NormalGameSpeed, 2));
	TestFalse(TEXT("não é quadro padrão"), Timeline.bUsedDefaults);

	for (int32 Frames = 0; Frames < 3000 && Fight.GetState().Round == 1; ++Frames)
	{
		Fight.StepFrame();
	}
	TestEqual(TEXT("o monstro não causou dano"), CountEvents(Fight, EJRPGBattleEventType::Damage, 1), 0);
	TestEqual(TEXT("a ação do monstro acabou"), CountEvents(Fight, EJRPGBattleEventType::ActionEnd, 1), 1);

	// O beat no último quadro do clip (40) ainda dispara; o golpe padrão (sem linha) não traz índice de ação
	FFight AtEnd;
	AtEnd.bLogFallbacks = false;
	AtEnd.RandOverride = []() { return 0; };
	FJRPGCombatant Edge = Foe(1, TEXT("edge"), 1000000, 100, 1000, 28);
	Edge.Swings[0].HitFrames = { 40 };
	AtEnd.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 1), Edge }, 1, false, 0);
	AtEnd.SubmitCommand(Attack(0, 1));
	for (int32 Frames = 0; Frames < 3000 && AtEnd.GetState().Round == 1; ++Frames)
	{
		AtEnd.StepFrame();
	}
	TestEqual(TEXT("o beat no último quadro dispara"), CountEvents(AtEnd, EJRPGBattleEventType::Damage, 1), 1);

	FFight NoSwing;
	NoSwing.bLogFallbacks = false;
	NoSwing.RandOverride = []() { return 0; };
	FJRPGCombatant Bare = Foe(1, TEXT("bare"), 1000000, 10, 1000);
	Bare.Swings.Reset();
	NoSwing.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 1), Bare }, 1, false, 0);
	NoSwing.SubmitCommand(Attack(0, 1));
	if (const FJRPGActionTimeline* Default = NoSwing.GetActiveTimeline())
	{
		TestEqual(TEXT("o golpe padrão não aponta para o clip 0 (Idle)"), Default->Steps.Num() > 0 ? Default->Steps[0].EntryIndex : 0, (int32)INDEX_NONE);
	}
	else
	{
		AddError(TEXT("o monstro sem golpe agiu primeiro"));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleReactionClipTest, "JRPG.Battle.ReactionClip", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleReactionClipTest::RunTest(const FString& Parameters)
{
	// cort_juggernaut_02_Damaged: beat 10 num clip de 7 quadros. A janela do juggle não passa do clip (7 quadros a rate 1
	// = 28 passos), não os 40 do beat cru
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	FJRPGCombatant Juggernaut = Foe(1, TEXT("juggernaut"), 1000000, 10, 1);
	Juggernaut.FlinchHigh.Beat = 10;
	Juggernaut.FlinchHigh.Rate = 1;
	Juggernaut.FlinchHigh.FrameCount = 7;
	Juggernaut.FlinchLow = Juggernaut.FlinchHigh;
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Juggernaut }, 1, false, 0);
	Fight.SubmitCommand(Attack(0, 1));
	for (int32 Frames = 0; Frames < 3000 && CountEvents(Fight, EJRPGBattleEventType::Damage, 0) + CountEvents(Fight, EJRPGBattleEventType::Block, 0) == 0
		&& Fight.GetState().Round == 1; ++Frames)
	{
		Fight.StepFrame();
	}
	const FJRPGBattleEvent* Hit = FirstEvent(Fight, EJRPGBattleEventType::Damage, 0);
	if (TestNotNull(TEXT("o herói acertou"), Hit))
	{
		TestEqual(TEXT("a janela do flinch é a do clip"), Fight.GetCombatants()[1].ReactionUntilFrame - Hit->Frame, UBattleFormulas::ReactionWindow(7, 8, 1));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleHoldExecutionTest, "JRPG.Battle.HoldExecution", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleHoldExecutionTest::RunTest(const FString& Parameters)
{
	// Com a execução segurada (a cena ainda entrando) o comando é aceito e guardado, mas a rodada não passa de Commands
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Foe(1, TEXT("a"), 1000000, 10, 1) }, 1, false, 0);
	Fight.SetHoldExecution(true);
	TestTrue(TEXT("o comando é aceito"), Fight.SubmitCommand(Attack(0, 1)));
	TestEqual(TEXT("segue em Commands"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Commands);
	TestNull(TEXT("nenhuma ação começou"), Fight.GetActiveTimeline());
	TestEqual(TEXT("nenhum ActionStart"), CountEvents(Fight, EJRPGBattleEventType::ActionStart), 0);
	TestEqual(TEXT("o comando ficou guardado"), (int32)Fight.GetState().Commands[0].Kind, (int32)EJRPGBattleCommandKind::Attack);

	Fight.SetHoldExecution(false);
	TestEqual(TEXT("soltou: a execução começou"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Execution);
	TestNotNull(TEXT("e a primeira ação está de pé"), Fight.GetActiveTimeline());
	TestEqual(TEXT("com o ActionStart"), CountEvents(Fight, EJRPGBattleEventType::ActionStart), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleArtsInFightTest, "JRPG.Battle.ArtsInFight", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleArtsInFightTest::RunTest(const FString& Parameters)
{
	UDataTable* Arts = TestArts();
	Arts->AddToRoot();

	// Uma Art desconhecida: aprendida na luta (no combatente), com o aviso uma vez, e o AP SOBE no primeiro golpe dela
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.ArtsTable = Arts;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 100, 100);
		Vahn.AP = 10;
		Fight.Begin({ Vahn, Foe(1, TEXT("a"), 1000000, 10, 1) }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Hi, Lo, Hi }));
		PlayUntilActionEnds(Fight, 0);

		TestEqual(TEXT("dois golpes simples e a Art: três golpes"), CountEvents(Fight, EJRPGBattleEventType::Damage, 0), 3);
		TestEqual(TEXT("a Art foi reconhecida"), CountEvents(Fight, EJRPGBattleEventType::ArtRecognized, 0), 1);
		TestEqual(TEXT("e aprendida, uma vez"), CountEvents(Fight, EJRPGBattleEventType::ArtLearned, 0), 1);
		TestTrue(TEXT("a lista do combatente cresceu"), Fight.GetCombatants()[0].KnownArts.Contains(TEXT("test_somersault")));
		TestEqual(TEXT("o AP subiu o APGain"), Fight.GetCombatants()[0].AP, 19);
		const FJRPGBattleEvent* Gain = FirstEvent(Fight, EJRPGBattleEventType::APChanged, 0);
		if (TestNotNull(TEXT("o aviso de AP"), Gain))
		{
			TestEqual(TEXT("o valor novo"), Gain->Value, 19);
			// o crédito vem no primeiro golpe da Art, não no começo da ação
			int32 Hits = 0;
			for (const FJRPGBattleEvent& Event : Fight.GetEvents())
			{
				if (&Event == Gain) { break; }
				Hits += Event.Type == EJRPGBattleEventType::Damage ? 1 : 0;
			}
			TestEqual(TEXT("depois dos dois golpes simples"), Hits, 2);
		}
	}

	// O alvo cai no 1º golpe: a cadeia não é cortada (o original bate tudo e joga o excesso fora), então a Art chega, é
	// aprendida e credita o AP como numa luta normal
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.ArtsTable = Arts;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 500, 100);
		Vahn.AP = 10;
		Fight.Begin({ Vahn, Foe(1, TEXT("a"), 1, 10, 1) }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Hi, Lo, Hi }));
		for (int32 Frames = 0; Frames < 2000 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestEqual(TEXT("os três golpes resolveram"), CountEvents(Fight, EJRPGBattleEventType::Damage, 0), 3);
		TestEqual(TEXT("o inimigo caiu uma vez"), CountEvents(Fight, EJRPGBattleEventType::Death, 1), 1);
		TestEqual(TEXT("a Art foi aprendida"), CountEvents(Fight, EJRPGBattleEventType::ArtLearned), 1);
		TestEqual(TEXT("o AP subiu o APGain"), Fight.GetCombatants()[0].AP, 19);
		TestTrue(TEXT("a lista cresceu"), Fight.GetCombatants()[0].KnownArts.Contains(TEXT("test_somersault")));
	}

	// O golpe baixo da Art erra o monstro que voa (classe 2): o Miss sai, não há dano, e o AP credita do mesmo jeito.
	// Com as botas que trazem o chute baixo livre (0x1D: as War God Boots do Gala, as Triumph do Vahn) os dois golpes simples acertam
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.ArtsTable = Arts;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 100, 100);
		Vahn.KnownArts = { TEXT("test_sweep") };
		Vahn.SwingBytes = { 0, 0, 0, UBattleFormulas::SwingFreeLowByte };
		FJRPGCombatant Flier = Foe(1, TEXT("flier"), 1000000, 10, 1);
		Flier.TargetClass = 2;
		Fight.Begin({ Vahn, Flier }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Lo, Lo, Lo }));   // as duas primeiras são golpes simples (0x1D, alcançam)
		PlayUntilActionEnds(Fight, 0);
		TestEqual(TEXT("dois golpes simples acertam"), CountEvents(Fight, EJRPGBattleEventType::Damage, 0), 2);
		TestEqual(TEXT("os dois golpes da Art erram pela altura"), CountEvents(Fight, EJRPGBattleEventType::Miss, 0), 2);
		TestEqual(TEXT("o AP creditou"), Fight.GetCombatants()[0].AP, 12);
	}

	// Sem botas especiais o golpe baixo simples (0x13) também erra o voador, não só o da Art: nenhum dos três acerta
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.ArtsTable = Arts;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 100, 100);
		Vahn.KnownArts = { TEXT("test_sweep") };
		FJRPGCombatant Flier = Foe(1, TEXT("flier"), 1000000, 10, 1);
		Flier.TargetClass = 2;
		Fight.Begin({ Vahn, Flier }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Lo, Lo, Lo }));
		PlayUntilActionEnds(Fight, 0);
		TestEqual(TEXT("nenhum golpe acerta o voador"), CountEvents(Fight, EJRPGBattleEventType::Damage, 0), 0);
		TestEqual(TEXT("os dois simples e os dois da Art erram"), CountEvents(Fight, EJRPGBattleEventType::Miss, 0), 4);
		TestEqual(TEXT("o monstro não perdeu HP"), Fight.GetCombatants()[1].HP, Fight.GetCombatants()[1].MaxHP);
	}

	// O chute alto restrito (0x0E, Noa e Gala) erra o monstro baixo (classe 3); o golpe de Arms (0x18) alcança
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Noa = Hero(0, TEXT("Noa"), 100000, 100, 100);
		FJRPGCombatant Frog = Foe(1, TEXT("frog"), 1000000, 10, 1);
		Frog.TargetClass = 3;
		Fight.Begin({ Noa, Frog }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Hi, Ar }));
		PlayUntilActionEnds(Fight, 0);
		TestEqual(TEXT("o chute alto erra o baixo"), CountEvents(Fight, EJRPGBattleEventType::Miss, 0), 1);
		TestEqual(TEXT("e o golpe de Arms acerta"), CountEvents(Fight, EJRPGBattleEventType::Damage, 0), 1);
	}
	Arts->RemoveFromRoot();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleSuperInFightTest, "JRPG.Battle.SuperInFight", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleSuperInFightTest::RunTest(const FString& Parameters)
{
	const UDataTable* Arts = UCoreSubsystem::ResolveDataTable(TEXT("DT_Arts"));
	if (!Arts || Arts->GetRowStruct() != FJRPGArtData::StaticStruct())
	{
		AddError(TEXT("DT_Arts (FJRPGArtData) não encontrado em /Game/Data nem no plugin"));
		return false;
	}
	const TArray<EJRPGArtButton> TriSomersaultButtons = { Hi, Lo, Hi, Hi, Hi, Lo, Hi };

	auto Fire = [&](int32 AP, TArray<FName> Known, int32& OutAP, int32& OutDamageEvents, int32& OutRecognized)
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.ArtsTable = Arts;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 300, 100);
		Vahn.AP = AP;
		Vahn.KnownArts = Known;
		FJRPGCombatant Dummy = Foe(1, TEXT("dummy"), 100000000, 10, 1);
		Fight.Begin({ Vahn, Dummy }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, TriSomersaultButtons));
		PlayUntilActionEnds(Fight, 0);
		OutAP = Fight.GetCombatants()[0].AP;
		OutDamageEvents = CountEvents(Fight, EJRPGBattleEventType::Damage, 0);
		bool bSuper = false;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			bSuper |= Event.Type == EJRPGBattleEventType::ArtRecognized && Event.ArtKey == TEXT("vahn_tri_somersault");
		}
		OutRecognized = bSuper ? 1 : 0;
	};

	const TArray<FName> Known = { TEXT("vahn_somersault"), TEXT("vahn_cyclone") };
	int32 AP = 0;
	int32 Hits = 0;
	int32 Super = 0;

	// Com o AP cheio a Super dispara: o AP CAI (100 -> 40) e o turno inteiro bate (as Arts de dentro não somam nada)
	Fire(100, Known, AP, Hits, Super);
	TestEqual(TEXT("a Super disparou"), Super, 1);
	TestEqual(TEXT("o AP caiu o APCost (100 - 60)"), AP, 40);
	TestTrue(TEXT("e bateu vários golpes"), Hits >= 8);

	// Sem AP para ela (50 < 60) a Super cai nas Arts dela, que somam como Arts soltas: 50 + 9 + 12 + 9 = 80
	int32 DowngradedHits = 0;
	Fire(50, Known, AP, DowngradedHits, Super);
	TestEqual(TEXT("a Super não saiu"), Super, 0);
	TestEqual(TEXT("o AP SUBIU com as Arts"), AP, 80);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleBlockInFightTest, "JRPG.Battle.BlockInFight", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleBlockInFightTest::RunTest(const FString& Parameters)
{
	// Um monstro que tem o clip de block e boa defesa de iniciativa/ATK bloqueia parte dos golpes: o Block sai, sem
	// dano; quem não tem o clip nunca bloqueia
	int32 Blocks = 0;
	int32 Hits = 0;
	int32 BlockedWithDamage = 0;
	for (int32 Seed = 1; Seed <= 60; ++Seed)
	{
		FFight Fight;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 20, 10);
		FJRPGCombatant Guard = Foe(1, TEXT("guard"), 100000000, 400, 100);
		Guard.bHasBlock = true;
		Guard.BlockClip.Beat = 5;
		Guard.BlockClip.Rate = 2;
		Fight.Begin({ Vahn, Guard }, Seed, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Ar, Ar }));
		PlayUntilActionEnds(Fight, 0);
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.SlotIndex != 0)
			{
				continue;
			}
			Blocks += Event.Type == EJRPGBattleEventType::Block ? 1 : 0;
			Hits += Event.Type == EJRPGBattleEventType::Damage ? 1 : 0;
		}
		// um golpe bloqueado e um que bate nunca são o mesmo HitIndex
		TSet<int32> BlockedHits;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.SlotIndex == 0 && Event.Type == EJRPGBattleEventType::Block)
			{
				BlockedHits.Add(Event.HitIndex);
			}
		}
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.SlotIndex == 0 && Event.Type == EJRPGBattleEventType::Damage && BlockedHits.Contains(Event.HitIndex))
			{
				++BlockedWithDamage;
			}
		}
	}
	TestTrue(TEXT("alguns golpes foram bloqueados"), Blocks > 5);
	TestTrue(TEXT("e alguns passaram"), Hits > 5);
	TestEqual(TEXT("um golpe bloqueado não dá dano"), BlockedWithDamage, 0);

	// Sem o clip de block, nunca
	FFight Fight;
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 20, 10), Foe(1, TEXT("plain"), 100000000, 400, 100) }, 7, false, 0);
	Fight.SubmitCommand(ArtsCommand(0, 1, { Ar, Ar, Ar, Ar }));
	PlayUntilActionEnds(Fight, 0);
	TestEqual(TEXT("sem block, sem Block"), CountEvents(Fight, EJRPGBattleEventType::Block), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleEndOnceTest, "JRPG.Battle.EndOnce", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleEndOnceTest::RunTest(const FString& Parameters)
{
	// A luta acaba uma vez só: depois da decisão não há mais eventos, comandos nem passos
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 500, 100), Foe(1, TEXT("a"), 1, 10, 1) }, 1, false, 0);
	Fight.SubmitCommand(Attack(0, 1));
	for (int32 Frames = 0; Frames < 2000 && !Fight.IsFinished(); ++Frames)
	{
		Fight.StepFrame();
	}
	TestTrue(TEXT("acabou"), Fight.IsFinished());
	const int32 Events = Fight.GetEvents().Num();
	const int32 Frame = Fight.GetState().Frame;
	for (int32 i = 0; i < 100; ++i)
	{
		Fight.StepFrame();
	}
	TestEqual(TEXT("depois do fim nada produz evento"), Fight.GetEvents().Num(), Events);
	TestEqual(TEXT("e o relógio parou"), Fight.GetState().Frame, Frame);
	TestFalse(TEXT("nem se aceita comando"), Fight.SubmitCommand(Attack(0, 1)));
	TestEqual(TEXT("uma Vitória"), CountEvents(Fight, EJRPGBattleEventType::Death, 1), 1);
	// Um golpe só também tem o resumo (Count 1): a tela mostra então só o Damage
	const FJRPGBattleEvent* OneHit = FirstEvent(Fight, EJRPGBattleEventType::ComboTotal, 0);
	const FJRPGBattleEvent* OneDamage = FirstEvent(Fight, EJRPGBattleEventType::Damage, 0);
	if (TestNotNull(TEXT("o resumo de um golpe"), OneHit) && TestNotNull(TEXT("e o golpe"), OneDamage))
	{
		TestEqual(TEXT("um golpe"), OneHit->Count, 1);
		TestEqual(TEXT("o Damage é o dano dele"), OneHit->Value, OneDamage->Value);
	}

	// As recompensas só são pagas uma vez
	TestFalse(TEXT("ainda não pagas"), Fight.GetState().bRewardsPaid);
	TestTrue(TEXT("a primeira reivindicação paga"), Fight.ClaimRewards());
	TestFalse(TEXT("a segunda não paga nada"), Fight.ClaimRewards());
	TestTrue(TEXT("e fica marcado no estado"), Fight.GetState().bRewardsPaid);

	// Uma luta que acaba de fora (EndBattle antes da hora): congela
	FFight Halted;
	Halted.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Foe(1, TEXT("a"), 100000, 10, 1) }, 1, false, 0);
	Halted.SubmitCommand(Attack(0, 1));
	Halted.Halt();
	const int32 HaltedEvents = Halted.GetEvents().Num();
	Halted.StepFrame();
	TestEqual(TEXT("congelada"), Halted.GetEvents().Num(), HaltedEvents);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleVersionRulesTest, "JRPG.Battle.VersionRules", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleVersionRulesTest::RunTest(const FString& Parameters)
{
	// Easy (diff.set 3) é a versão japonesa: a mesma luta instala o registro cru e paga o EXP inteiro. Normal é a
	// americana: o boost dos stats e o EXP x3/4. O Gimard (id 10): HP 99, stats [60 AGL, 23 ATK, 12 UDF, 15 LDF, 16 INT, 22 SPD], 55 EXP
	FJRPGEnemyData Gimard;
	Gimard.Key = TEXT("gimard");
	Gimard.BaseHP = 99;
	Gimard.BaseAGL = 60;
	Gimard.BaseATK = 23;
	Gimard.BaseUDF = 12;
	Gimard.BaseLDF = 15;
	Gimard.BaseINT = 16;
	Gimard.BaseSPD = 22;
	Gimard.EXP = 55;
	Gimard.Element = EJRPGElement::Fire;
	Gimard.TargetClass = 0;
	Gimard.SizeClass = 18;

	const FJRPGCombatant Japan = UBattleSubsystem::MakeEnemyCombatant(Gimard, {}, 1, false, EJRPGRuleset::Japan, nullptr);
	TestEqual(TEXT("Japan: o ATK cru"), Japan.ATK, 23);
	TestEqual(TEXT("Japan: a UDF crua"), Japan.UDF, 12);
	TestEqual(TEXT("Japan: a LDF crua"), Japan.LDF, 15);
	TestEqual(TEXT("Japan: o HP"), Japan.MaxHP, 99);

	// USA, encontro aleatório: UDF/LDF x7/4 (dois shifts truncando); a luta roteirizada: ATK x5/4, UDF/LDF x2
	const FJRPGCombatant UsaRandom = UBattleSubsystem::MakeEnemyCombatant(Gimard, {}, 1, false, EJRPGRuleset::USA, nullptr);
	TestEqual(TEXT("USA aleatório: UDF 12 + 6 + 3"), UsaRandom.UDF, 21);
	TestEqual(TEXT("USA aleatório: LDF 15 + 7 + 3"), UsaRandom.LDF, 25);
	TestEqual(TEXT("USA aleatório: o ATK não muda"), UsaRandom.ATK, 23);
	const FJRPGCombatant UsaScripted = UBattleSubsystem::MakeEnemyCombatant(Gimard, {}, 1, true, EJRPGRuleset::USA, nullptr);
	TestEqual(TEXT("USA roteirizada: ATK x5/4"), UsaScripted.ATK, 28);
	TestEqual(TEXT("USA roteirizada: UDF x2"), UsaScripted.UDF, 24);
	TestEqual(TEXT("USA roteirizada: LDF x2"), UsaScripted.LDF, 30);

	// O EXP: três heróis vivos, 55 de EXP cru: 55 - 55>>2 = 42 -> 14 cada na USA; o inteiro (55 -> 19) no Japão
	TestEqual(TEXT("USA: o pool"), UJRPGBattleRules::VictoryEXPPool(Gimard.EXP, EJRPGRuleset::USA), 42);
	TestEqual(TEXT("USA: 14 cada"), UJRPGBattleRules::VictoryEXPShare(UJRPGBattleRules::VictoryEXPPool(Gimard.EXP, EJRPGRuleset::USA), 3), 14);
	TestEqual(TEXT("Japan: o pool inteiro"), UJRPGBattleRules::VictoryEXPPool(Gimard.EXP, EJRPGRuleset::Japan), 55);
	TestEqual(TEXT("Japan: 19 cada"), UJRPGBattleRules::VictoryEXPShare(UJRPGBattleRules::VictoryEXPPool(Gimard.EXP, EJRPGRuleset::Japan), 3), 19);

	// A foto leva o elemento, a classe de altura e, das linhas do DT_EnemyActions, o block, o flinch e os golpes
	TArray<FJRPGEnemyActionData> Actions;
	auto AddAction = [&](int32 Index, int32 Tag, std::initializer_list<int32> Hits, int32 Cost, int32 Rate, int32 Frames)
	{
		FJRPGEnemyActionData& A = Actions.AddDefaulted_GetRef();
		A.Enemy = TEXT("gimard");
		A.ActionIndex = Index;
		A.Tag = Tag;
		A.HitFrames = Hits;
		A.Power = { Tag, 0, 0, 0 };
		A.AGLCost = Cost;
		A.Rate = Rate;
		A.FrameCount = Frames;
		A.Clip = FString::Printf(TEXT("Clip%d"), Index);
	};
	// Fora de ordem de propósito: a foto ordena pelo ActionIndex
	AddAction(7, 15, { 8 }, 32, 2, 40);
	AddAction(5, 11, { 5 }, 0, 2, 20);
	AddAction(2, 2, { 9 }, 0, 2, 30);
	AddAction(6, 13, { 7 }, 28, 2, 40);
	AddAction(4, 5, {}, 0, 2, 40);
	const FJRPGCombatant Full = UBattleSubsystem::MakeEnemyCombatant(Gimard, Actions, 3, false, EJRPGRuleset::USA, nullptr);
	TestEqual(TEXT("o elemento"), (int32)Full.Element, (int32)EJRPGElement::Fire);
	TestTrue(TEXT("tem block"), Full.bHasBlock);
	TestEqual(TEXT("o beat do block"), Full.BlockClip.Beat, 5);
	TestTrue(TEXT("tem levantar"), Full.bHasGetUp);
	TestEqual(TEXT("a janela do flinch alto"), Full.FlinchHigh.Beat, 9);
	TestEqual(TEXT("dois golpes"), Full.Swings.Num(), 2);
	TestEqual(TEXT("na ordem do arquivo"), Full.Swings.Num() == 2 ? Full.Swings[0].ActionIndex : -1, 6);
	TestEqual(TEXT("com o custo de AGL"), Full.Swings.Num() == 2 ? Full.Swings[1].AGLCost : -1, 32);
	TestEqual(TEXT("a classe de tamanho (o alcance do golpe)"), Full.SizeClass, 18);
	TestEqual(TEXT("o nível"), Full.Level, 3);
	TestEqual(TEXT("o time dos inimigos"), Full.Team, 1);
	TestEqual(TEXT("o pool de AGL"), Full.MaxCommandGauge, 60);
	return true;
}

// --- A pose de vitória: o tier pelo HP e pelas rodadas, a coluna pelos dois sorteios (FUN_8004E568) -------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleVictoryPoseTest, "JRPG.Battle.VictoryPose", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleVictoryPoseTest::RunTest(const FString& Parameters)
{
	// O tier pelos quartos do HP
	TestEqual(TEXT("HP cheio"), UJRPGBattleRules::VictoryPoseTier(100, 100, 0, false), 0);
	TestEqual(TEXT("3/4"), UJRPGBattleRules::VictoryPoseTier(75, 100, 0, false), 0);
	TestEqual(TEXT("abaixo de 3/4"), UJRPGBattleRules::VictoryPoseTier(74, 100, 0, false), 1);
	TestEqual(TEXT("metade"), UJRPGBattleRules::VictoryPoseTier(50, 100, 0, false), 1);
	TestEqual(TEXT("abaixo da metade"), UJRPGBattleRules::VictoryPoseTier(49, 100, 0, false), 2);
	TestEqual(TEXT("1/4"), UJRPGBattleRules::VictoryPoseTier(25, 100, 0, false), 2);
	TestEqual(TEXT("abaixo de 1/4"), UJRPGBattleRules::VictoryPoseTier(24, 100, 0, false), 3);
	// A luta longa envelhece: a rodada 2 leva o 0 ao 1, a segunda passada pede a 4; o 3 não passa disso; o status força o 4
	TestEqual(TEXT("rodada 2"), UJRPGBattleRules::VictoryPoseTier(100, 100, 2, false), 1);
	TestEqual(TEXT("rodada 4"), UJRPGBattleRules::VictoryPoseTier(100, 100, 4, false), 2);
	TestEqual(TEXT("rodada 6"), UJRPGBattleRules::VictoryPoseTier(100, 100, 6, false), 2);
	TestEqual(TEXT("o 3 não envelhece"), UJRPGBattleRules::VictoryPoseTier(1, 100, 9, false), 3);
	TestEqual(TEXT("status fraco"), UJRPGBattleRules::VictoryPoseTier(100, 100, 0, true), 4);

	// A coluna: o par pelo primeiro sorteio, o membro pelo segundo
	TestEqual(TEXT("tier 0, passa, ímpar"), UJRPGBattleRules::VictoryPoseColumn(0, 1, 1), 1);
	TestEqual(TEXT("tier 0, falha, par"), UJRPGBattleRules::VictoryPoseColumn(0, 4, 2), 2);
	TestEqual(TEXT("tier 1, falha"), UJRPGBattleRules::VictoryPoseColumn(1, 2, 0), 2);
	TestEqual(TEXT("tier 2, passa"), UJRPGBattleRules::VictoryPoseColumn(2, 1, 1), 3);
	TestEqual(TEXT("tier 2, falha"), UJRPGBattleRules::VictoryPoseColumn(2, 2, 0), 4);
	TestEqual(TEXT("tier 3, passa"), UJRPGBattleRules::VictoryPoseColumn(3, 1, 0), 4);
	TestEqual(TEXT("tier 3, falha"), UJRPGBattleRules::VictoryPoseColumn(3, 4, 1), 3);
	TestEqual(TEXT("tier 4 é sempre o fraco"), UJRPGBattleRules::VictoryPoseColumn(4, 0, 7), 5);

	TestEqual(TEXT("o clip da coluna 0"), UJRPGBattleRules::VictoryPoseClipName(0), FName(TEXT("Victory1")));
	TestEqual(TEXT("o clip da coluna 5"), UJRPGBattleRules::VictoryPoseClipName(5), FName(TEXT("VictoryWeak2")));
	TestEqual(TEXT("fora da tabela"), UJRPGBattleRules::VictoryPoseClipName(6), FName(NAME_None));

	// Quem posa (bug 89): quem fez a última ação, de pé; senão um de pé sorteado; o Songi força o lugar
	const TArray<bool> AllUp = { true, true, true };
	const TArray<bool> NoaDown = { true, false, true };
	TestEqual(TEXT("a Noa matou o último: ela posa, não o líder"), UJRPGBattleRules::VictoryPoseSeat(1, AllUp, -1, 0), 1);
	TestEqual(TEXT("o Gala matou o último"), UJRPGBattleRules::VictoryPoseSeat(2, AllUp, -1, 0), 2);
	TestEqual(TEXT("quem agiu caiu: o sorteio, 1º de pé"), UJRPGBattleRules::VictoryPoseSeat(1, NoaDown, -1, 0), 0);
	TestEqual(TEXT("quem agiu caiu: o sorteio, 2º de pé"), UJRPGBattleRules::VictoryPoseSeat(1, NoaDown, -1, 1), 2);
	TestEqual(TEXT("um monstro agiu por último: o sorteio"), UJRPGBattleRules::VictoryPoseSeat(-1, AllUp, -1, 4), 1);
	TestEqual(TEXT("sorteio negativo não sai da faixa"), UJRPGBattleRules::VictoryPoseSeat(-1, AllUp, -1, -7), 1);
	TestEqual(TEXT("Songi 0xB3 força o lugar 2"), UJRPGBattleRules::VictoryPoseSeat(0, AllUp, 0xB3, 0), 2);
	TestEqual(TEXT("Songi 0xB4 força o lugar 1"), UJRPGBattleRules::VictoryPoseSeat(2, AllUp, 0xB4, 0), 1);
	TestEqual(TEXT("Songi com o lugar forçado caído: fica quem agiu"), UJRPGBattleRules::VictoryPoseSeat(2, NoaDown, 0xB4, 0), 2);
	TestEqual(TEXT("grupo de 2, Songi 0xB3 sem lugar 2"), UJRPGBattleRules::VictoryPoseSeat(1, TArray<bool>{ true, true }, 0xB3, 0), 1);
	TestEqual(TEXT("ninguém de pé"), UJRPGBattleRules::VictoryPoseSeat(0, TArray<bool>{ false, false }, -1, 0), -1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleDeterminismTest, "JRPG.Battle.Determinism", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleDeterminismTest::RunTest(const FString& Parameters)
{
	UDataTable* Arts = TestArts();
	Arts->AddToRoot();

	// A mesma semente + os mesmos comandos + os mesmos inputs nos mesmos quadros dão EXATAMENTE a mesma lista de eventos
	auto Play = [Arts](int32 Seed, TArray<FJRPGBattleEvent>& OutEvents, int32& OutFrame)
	{
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.ArtsTable = Arts;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 900, 80, 60);
		Vahn.PieceATK = { 30, 20, 10, 0, 0 };
		FJRPGCombatant Noa = Hero(1, TEXT("Noa"), 700, 60, 90);
		Noa.bLeftHanded = true;
		FJRPGCombatant Gala = Hero(2, TEXT("Gala"), 1200, 100, 30);
		FJRPGCombatant A = Foe(3, TEXT("a"), 800, 70, 55);
		A.bHasBlock = true;
		A.BlockClip.Beat = 5;
		A.BlockClip.Rate = 2;
		A.bHasGetUp = true;
		A.FlinchHigh.Beat = 20;
		A.FlinchHigh.Rate = 2;
		A.FlinchLow = A.FlinchHigh;
		FJRPGCombatant B = Foe(4, TEXT("b"), 600, 90, 75);
		B.TargetClass = 2;
		Fight.Begin({ Vahn, Noa, Gala, A, B }, Seed, false, 0);

		int32 Frames = 0;
		int32 Round = 0;
		int32 Guard = 0;
		while (!Fight.IsFinished() && Frames < 60000 && ++Guard < 200000)
		{
			if (Fight.GetState().Stage == EJRPGBattleStage::Commands)
			{
				++Round;
				// Os comandos variam por rodada: Attack, uma Art de teste, uma cadeia de Arms
				for (const FJRPGCombatant& C : Fight.GetCombatants())
				{
					if (!C.bAlive || C.OwnerPlayer < 0 || C.Type == EJRPGCombatantType::Enemy)
					{
						continue;
					}
					const int32 Target = Fight.LowestLivingFoe(C);
					switch ((Round + C.SlotIndex) % 3)
					{
					case 0:  Fight.SubmitCommand(Attack(C.SlotIndex, Target)); break;
					case 1:  Fight.SubmitCommand(ArtsCommand(C.SlotIndex, Target, { Hi, Lo, Hi })); break;
					default: Fight.SubmitCommand(ArtsCommand(C.SlotIndex, Target, { Ar, Se, Lo })); break;
					}
				}
				continue;
			}
			// Os mesmos inputs nos mesmos quadros (o parry ainda não muda o resultado, mas faz parte da entrada)
			if (Frames % 97 == 0)
			{
				FJRPGBattleInput Input;
				Input.PlayerIndex = 0;
				Input.Slot = 0;
				Input.Frame = Fight.GetState().Frame;
				Fight.SubmitInput(Input);
			}
			Fight.StepFrame();
			++Frames;
		}
		OutEvents = Fight.GetEvents();
		OutFrame = Fight.GetState().Frame;
		return Fight.IsFinished();
	};

	int32 Differing = 0;
	TArray<FJRPGBattleEvent> Previous;
	for (int32 Seed = 1; Seed <= 12; ++Seed)
	{
		TArray<FJRPGBattleEvent> First;
		TArray<FJRPGBattleEvent> Second;
		int32 FrameA = 0;
		int32 FrameB = 0;
		const bool bEndedA = Play(Seed, First, FrameA);
		const bool bEndedB = Play(Seed, Second, FrameB);
		TestTrue(FString::Printf(TEXT("semente %d: a luta acaba"), Seed), bEndedA && bEndedB);
		TestTrue(FString::Printf(TEXT("semente %d: eventos idênticos"), Seed), SameEvents(First, Second));
		TestEqual(FString::Printf(TEXT("semente %d: o mesmo quadro final"), Seed), FrameA, FrameB);
		TestTrue(TEXT("e há o que comparar"), First.Num() > 30);
		Differing += (Seed > 1 && !SameEvents(First, Previous)) ? 1 : 0;
		Previous = First;
	}
	TestTrue(TEXT("sementes diferentes dão lutas diferentes"), Differing > 6);
	Arts->RemoveFromRoot();
	return true;
}

// --- O ritmo do original: o clip do atacante, a reação do alvo, a faixa Done e só então o teste de fim ----------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattlePostActionHoldTest, "JRPG.Battle.PostActionHold", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattlePostActionHoldTest::RunTest(const FString& Parameters)
{
	// Sem clips: os quadros padrão do herói (30 de aproximação + 48 de golpe, o golpe no quadro 42) e nenhuma cauda
	FJRPGTimelineDefaults D;
	TestEqual(TEXT("o original não tem cauda: a ação acaba no fim do último clip"), D.TailFrames, 0);
	const int32 HitFrame = D.LeadFrames + D.SwingHitFrame;
	const int32 ActionEnd = D.LeadFrames + D.SwingFrames;

	// Um flinch que dura mais que o resto do golpe: a próxima ação espera por ele, depois os 60 da faixa Done e os ~6 passos
	{
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Dummy = Foe(1, TEXT("dummy"), 1000000, 10, 1, 28);   // o pool paga um golpe só
		Dummy.Reactions.FlinchHighFrames = 100;
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Dummy }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		for (int32 Frames = 0; Frames < 2000 && CountEvents(Fight, EJRPGBattleEventType::ActionStart, 1) == 0; ++Frames)
		{
			Fight.StepFrame();
		}
		const FJRPGBattleEvent* End = FirstEvent(Fight, EJRPGBattleEventType::ActionEnd, 0);
		const FJRPGBattleEvent* Hit = FirstEvent(Fight, EJRPGBattleEventType::Damage, 0);
		const FJRPGBattleEvent* Next = FirstEvent(Fight, EJRPGBattleEventType::ActionStart, 1);
		if (TestNotNull(TEXT("o golpe"), Hit) && TestNotNull(TEXT("o fim da ação"), End) && TestNotNull(TEXT("a ação seguinte"), Next))
		{
			TestEqual(TEXT("o golpe cai no quadro dele"), Hit->Frame, HitFrame);
			TestEqual(TEXT("a ação acaba no fim do clip, sem cauda"), End->Frame, ActionEnd);
			TestEqual(TEXT("o evento traz a escala em vigor"), Hit->GameSpeed, UBattleFormulas::NormalGameSpeed);
			// Reação até HitFrame + 100 (> ActionEnd), + Done 60 + passos 6
			TestEqual(TEXT("a próxima ação espera a reação, a faixa Done e os passos"), Next->Frame, HitFrame + 100 + D.DoneBandFrames + D.PassGapFrames);
		}
	}

	// Com a reação mais curta que o golpe, vale só o fim do clip + 60 + 6: nenhuma ação começa antes disso
	{
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Dummy = Foe(1, TEXT("dummy"), 1000000, 10, 1, 28);
		Dummy.Reactions.FlinchHighFrames = 10;
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Dummy }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		for (int32 Frames = 0; Frames < 2000 && CountEvents(Fight, EJRPGBattleEventType::ActionStart, 1) == 0; ++Frames)
		{
			Fight.StepFrame();
		}
		const FJRPGBattleEvent* Next = FirstEvent(Fight, EJRPGBattleEventType::ActionStart, 1);
		if (TestNotNull(TEXT("a ação seguinte"), Next))
		{
			TestEqual(TEXT("o clip do atacante, a faixa Done e os passos"), Next->Frame, ActionEnd + D.DoneBandFrames + D.PassGapFrames);
		}
	}

	// Cai e levanta: a próxima ação espera o knockdown E o levantar
	{
		auto Play = [&](int32 MaxHP, int32& OutDamage, int32& OutFlags, int32& OutNextFrame)
		{
			FFight Fight;
			Fight.bLogFallbacks = false;
			Fight.RandOverride = []() { return 0; };
			FJRPGCombatant Dummy = Foe(1, TEXT("dummy"), MaxHP, 10, 1, 28);
			Dummy.bHasGetUp = true;
			Dummy.Reactions.KnockdownFrames = 70;
			Dummy.Reactions.GetUpFrames = 90;
			Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 500, 100), Dummy }, 1, false, 0);
			Fight.SubmitCommand(Attack(0, 1));
			for (int32 Frames = 0; Frames < 2000 && CountEvents(Fight, EJRPGBattleEventType::ActionStart, 1) == 0; ++Frames)
			{
				Fight.StepFrame();
			}
			const FJRPGBattleEvent* Hit = FirstEvent(Fight, EJRPGBattleEventType::Damage, 0);
			OutDamage = Hit ? Hit->Value : 0;
			OutFlags = Hit ? Hit->Flags : 0;
			const FJRPGBattleEvent* Next = FirstEvent(Fight, EJRPGBattleEventType::ActionStart, 1);
			OutNextFrame = Next ? Next->Frame : -1;
		};
		int32 Damage = 0;
		int32 Flags = 0;
		int32 NextFrame = 0;
		Play(100000000, Damage, Flags, NextFrame);   // só para medir o dano
		TestTrue(TEXT("com HP enorme só flinch"), (Flags & FJRPGBattleEventFlag::Knockdown) == 0 && Damage > 0);
		int32 Ignored = 0;
		Play(Damage * 2, Ignored, Flags, NextFrame);   // o golpe passa de ¼ do HP máximo e o alvo sobrevive
		TestTrue(TEXT("o golpe derruba"), (Flags & FJRPGBattleEventFlag::Knockdown) != 0);
		TestEqual(TEXT("a próxima ação espera o knockdown e o levantar"), NextFrame, HitFrame + 70 + 90 + D.DoneBandFrames + D.PassGapFrames);
	}

	// A vitória só é testada depois da queda do monstro (o knockdown e o fade) e da faixa Done, nunca no meio da ação
	{
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.RandOverride = []() { return 0; };
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 500, 100), Foe(1, TEXT("dummy"), 1, 10, 1, 28) }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		bool bFinishedAtActionEnd = true;
		for (int32 Frames = 0; Frames < 2000 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
			if (bFinishedAtActionEnd && CountEvents(Fight, EJRPGBattleEventType::ActionEnd, 0) == 1)
			{
				bFinishedAtActionEnd = Fight.IsFinished();
				break;
			}
		}
		TestFalse(TEXT("no fim da ação a luta ainda não foi decidida"), bFinishedAtActionEnd);
		for (int32 Frames = 0; Frames < 2000 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestTrue(TEXT("a luta acabou"), Fight.IsFinished());
		TestEqual(TEXT("Vitória"), (int32)Fight.GetResult(), (int32)EJRPGBattleResult::Victory);
		const FJRPGBattleEvent* Death = FirstEvent(Fight, EJRPGBattleEventType::Death, 1);
		if (TestNotNull(TEXT("a queda"), Death))
		{
			TestEqual(TEXT("o Death traz o fade do monstro"), Death->Value, D.EnemyDeathFadeFrames);
			const int32 FallDone = Death->Frame + D.EnemyKnockdownFrames + D.EnemyDeathFadeFrames;
			TestEqual(TEXT("a vitória: depois da queda inteira e dos 60 da faixa Done"), Fight.GetState().Frame, FMath::Max(ActionEnd, FallDone) + D.DoneBandFrames);
		}
	}

	// O herói que morre: o knockdown e o Dying (a entrada 7) são esperados; o Death não traz fade (o caído repete)
	{
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Brute = Foe(1, TEXT("brute"), 100000, 5000, 1000, 28);   // age primeiro e bate uma vez
		Fight.Begin({ Hero(0, TEXT("Vahn"), 1, 100, 1), Brute }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		for (int32 Frames = 0; Frames < 2000 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestTrue(TEXT("a luta acabou"), Fight.IsFinished());
		TestEqual(TEXT("Derrota"), (int32)Fight.GetResult(), (int32)EJRPGBattleResult::Defeat);
		const FJRPGBattleEvent* Death = FirstEvent(Fight, EJRPGBattleEventType::Death, 0);
		const FJRPGBattleEvent* End = FirstEvent(Fight, EJRPGBattleEventType::ActionEnd, 1);
		if (TestNotNull(TEXT("a queda do herói"), Death) && TestNotNull(TEXT("o fim da ação do monstro"), End))
		{
			TestEqual(TEXT("sem fade no herói"), Death->Value, 0);
			const int32 FallDone = Death->Frame + D.HeroKnockdownFrames + D.HeroDyingFrames;
			TestEqual(TEXT("a derrota: depois do Knockdown + Dying e da faixa Done"), Fight.GetState().Frame, FMath::Max(End->Frame, FallDone) + D.DoneBandFrames);
		}
	}

	// A condição do começo do turno que mata: a queda tem o mesmo ritmo do fim de uma ação (a luta não é decidida no quadro da
	// morte, nem o próximo agente entra nele)
	{
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.RandOverride = []() { return 0; };
		FJRPGCombatant Poisoned = Hero(0, TEXT("Vahn"), 100000, 500, 100);
		FJRPGBattleCondition Poison;
		Poison.Name = TEXT("Poison");
		Poison.bActsAtTurnStart = true;
		Poison.DamagePerTurn = 100000;   // mata no começo do turno do herói
		Poisoned.Conditions.Add(Poison);
		Fight.Begin({ Poisoned, Foe(1, TEXT("dummy"), 100000, 10, 1, 28) }, 1, false, 0);
		Fight.SubmitCommand(Attack(0, 1));
		for (int32 Frames = 0; Frames < 3000 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestTrue(TEXT("a luta acabou"), Fight.IsFinished());
		TestEqual(TEXT("Derrota"), (int32)Fight.GetResult(), (int32)EJRPGBattleResult::Defeat);
		TestEqual(TEXT("o herói envenenado nunca agiu"), CountEvents(Fight, EJRPGBattleEventType::ActionStart, 0), 0);
		const FJRPGBattleEvent* Death = FirstEvent(Fight, EJRPGBattleEventType::Death, 0);
		if (TestNotNull(TEXT("a queda por condição"), Death))
		{
			const int32 FallDone = Death->Frame + D.HeroKnockdownFrames + D.HeroDyingFrames;
			TestEqual(TEXT("a derrota espera o Knockdown + Dying e a faixa Done, como depois de uma ação"), Fight.GetState().Frame, FMath::Max(Death->Frame, FallDone) + D.DoneBandFrames);
			for (const FJRPGBattleEvent& Event : Fight.GetEvents())
			{
				if (Event.Type == EJRPGBattleEventType::ActionStart && Event.SlotIndex == 1)
				{
					TestTrue(TEXT("o monstro não entra no quadro da morte"), Event.Frame < Death->Frame);
				}
			}
		}
	}

	// Numa Art tudo anda a 4: o alvo toma o golpe nessa escala e a espera pela reação dele dobra (o fim da Art devolve o 8)
	{
		UDataTable* Arts = TestArts();
		Arts->AddToRoot();
		FFight Fight;
		Fight.bLogFallbacks = false;
		Fight.RandOverride = []() { return 0; };
		Fight.ArtsTable = Arts;
		FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 100, 100);
		Vahn.KnownArts = { TEXT("test_somersault") };
		Fight.Begin({ Vahn, Foe(1, TEXT("dummy"), 1000000, 10, 1, 28) }, 1, false, 0);
		Fight.SubmitCommand(ArtsCommand(0, 1, { Hi, Lo, Hi }));
		PlayUntilActionEnds(Fight, 0);
		const FJRPGBattleEvent* LastArtHit = nullptr;
		for (const FJRPGBattleEvent& Event : Fight.GetEvents())
		{
			if (Event.Type == EJRPGBattleEventType::Damage && (Event.Flags & FJRPGBattleEventFlag::ArtHit))
			{
				LastArtHit = &Event;
			}
		}
		if (TestNotNull(TEXT("o golpe da Art"), LastArtHit))
		{
			TestEqual(TEXT("a escala de uma Art"), LastArtHit->GameSpeed, 4);
			const int32 Normal = (LastArtHit->Flags & FJRPGBattleEventFlag::LowHit) ? D.EnemyFlinchLowFrames : D.EnemyFlinchHighFrames;
			// Bug 78: lenta só até o clip da Art acabar (FUN_801E93C8 devolve o 8 a todos), o resto da reação a 8
			const FJRPGActionTimeline& Timeline = Fight.GetState().Action.Timeline;
			int32 ArtEnd = INDEX_NONE;
			for (const FJRPGActionStep& Step : Timeline.Steps)
			{
				if (Step.Kind == EJRPGActionStepKind::Art)
				{
					ArtEnd = Timeline.StartFrame + Step.EndFrame;
				}
			}
			TestTrue(TEXT("o passo da Art na timeline"), ArtEnd != INDEX_NONE);
			const int32 SlowLeft = FMath::Max(ArtEnd - LastArtHit->Frame, 0);
			const int32 SlowProgress = SlowLeft * 4 / 8;
			const int32 Expected = Normal <= SlowProgress ? Normal * 2 : SlowLeft + (Normal - SlowProgress);
			TestEqual(TEXT("a espera pelo flinch: lenta até o fim da Art, depois a 8"), Fight.GetCombatants()[1].ReactionHoldUntilFrame - LastArtHit->Frame, Expected);
		}
		Arts->RemoveFromRoot();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleHeroCutTest, "JRPG.Battle.HeroCut", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleHeroCutTest::RunTest(const FString& Parameters)
{
	// O golpe seguinte de uma cadeia do herói entra no quadro B + 3 do primeiro beat do golpe atual (o gate +0x76 é 0 em todo golpe
	// padrão): Arms com beat 7 a rate 2 corta aos 20 quadros lógicos, um chute com beat 5 aos 16; o último golpe toca até o fim
	FFight Fight;
	Fight.bLogFallbacks = false;
	Fight.RandOverride = []() { return 0; };
	FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 100, 100);
	Vahn.SwingProfiles.SetNum(4);
	Vahn.SwingProfiles[static_cast<int32>(Ar)].PowerBytes = { 0x18 };
	Vahn.SwingProfiles[static_cast<int32>(Ar)].Beats = { 7 };
	Vahn.SwingProfiles[static_cast<int32>(Ar)].Rate = 2;
	Vahn.SwingProfiles[static_cast<int32>(Lo)].PowerBytes = { 0x13 };
	Vahn.SwingProfiles[static_cast<int32>(Lo)].Beats = { 5 };
	Vahn.SwingProfiles[static_cast<int32>(Lo)].Rate = 2;
	Fight.Begin({ Vahn, Foe(1, TEXT("dummy"), 1000000, 10, 1) }, 1, false, 0);
	Fight.SubmitCommand(ArtsCommand(0, 1, { Ar, Lo, Ar }));
	const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline();
	if (!TestNotNull(TEXT("a ação começou"), Timeline) || !TestEqual(TEXT("três golpes"), Timeline->Steps.Num(), 3))
	{
		return false;
	}
	const FJRPGTimelineDefaults& D = Fight.Defaults;
	TestEqual(TEXT("Arms: o corte no beat 7 + 3"), Timeline->Steps[0].EndFrame - Timeline->Steps[0].StartFrame, UBattleFormulas::ClipFramesToSteps(7 + 3, 8, 2));
	TestEqual(TEXT("(20 quadros lógicos)"), Timeline->Steps[0].EndFrame - Timeline->Steps[0].StartFrame, 20);
	TestEqual(TEXT("o chute entra aos 20"), Timeline->Steps[1].StartFrame, D.LeadFrames + 20);
	TestEqual(TEXT("o chute: o corte no beat 5 + 3"), Timeline->Steps[1].EndFrame - Timeline->Steps[1].StartFrame, UBattleFormulas::ClipFramesToSteps(5 + 3, 8, 2));
	TestEqual(TEXT("(16 quadros lógicos)"), Timeline->Steps[1].EndFrame - Timeline->Steps[1].StartFrame, 16);
	TestEqual(TEXT("o último entra depois dos dois cortes"), Timeline->Steps[2].StartFrame, D.LeadFrames + 20 + 16);
	TestEqual(TEXT("o último toca o clip inteiro"), Timeline->Steps[2].EndFrame - Timeline->Steps[2].StartFrame, D.SwingFrames);
	TestEqual(TEXT("e a ação acaba aí, sem cauda"), Timeline->TotalFrames, Timeline->Steps[2].EndFrame);
	// O golpe do primeiro passo cai antes do corte (o beat 7 a rate 2 é o quadro 12)
	if (TestTrue(TEXT("os golpes"), Timeline->Hits.Num() == 3))
	{
		TestEqual(TEXT("o 1º golpe no quadro do beat"), Timeline->Hits[0].Frame, D.LeadFrames + UBattleFormulas::HitStepForBeat(7, 8, 2));
		TestTrue(TEXT("antes do corte"), Timeline->Hits[0].Frame < Timeline->Steps[1].StartFrame);
	}

	// Sem o beat lido, o corte padrão da timeline
	FFight Plain;
	Plain.bLogFallbacks = false;
	Plain.RandOverride = []() { return 0; };
	Plain.Defaults.SwingCutFrame = 30;
	Plain.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Foe(1, TEXT("dummy"), 1000000, 10, 1) }, 1, false, 0);
	Plain.SubmitCommand(ArtsCommand(0, 1, { Ar, Ar }));
	if (const FJRPGActionTimeline* Default = Plain.GetActiveTimeline())
	{
		TestEqual(TEXT("sem beat: o corte padrão"), Default->Steps.Num() == 2 ? Default->Steps[0].EndFrame - Default->Steps[0].StartFrame : -1, 30);
	}
	else
	{
		AddError(TEXT("a ação sem perfil não começou"));
	}
	return true;
}

// --- O Spirit ----------------------------------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleSpiritTest, "JRPG.Battle.Spirit", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleSpiritTest::RunTest(const FString& Parameters)
{
	// Vahn (AGL 160, AP 10) faz Spirit contra um monstro de HP enorme: a postura vale do commit ao fim da rodada, o turno é um
	// passo só sem golpe, rende 32 de AP, e a rodada seguinte abre com o gauge estendido, min(160 * 7/5 + 8, 288) = 232
	FFight Fight;
	Fight.RandOverride = []() { return 0; };
	FJRPGCombatant Vahn = Hero(0, TEXT("Vahn"), 100000, 100, 100, 160);
	Vahn.AP = 10;
	Fight.Begin({ Vahn, Foe(1, TEXT("a"), 100000, 100, 20) }, 1, false, 0);

	FJRPGBattleCommand Spirit = Attack(0, 0);
	Spirit.Kind = EJRPGBattleCommandKind::Guard;   // sem alvo: o TargetSlot (ele mesmo) é ignorado
	FString Why;
	TestTrue(TEXT("o Spirit é aceito"), Fight.SubmitCommand(Spirit, &Why));
	TestTrue(TEXT("a postura começa no commit"), Fight.GetCombatants()[0].bGuarding);

	bool bSawSpirit = false;
	bool bGuardedAllRound = true;
	for (int32 Frames = 0; Frames < 5000 && Fight.GetState().Round == 1 && !Fight.IsFinished(); ++Frames)
	{
		if (const FJRPGActionTimeline* Timeline = Fight.GetActiveTimeline())
		{
			if (Timeline->SlotIndex == 0)
			{
				bSawSpirit |= Timeline->Steps.Num() == 1 && Timeline->Steps[0].Kind == EJRPGActionStepKind::Spirit
					&& Timeline->Hits.IsEmpty() && Timeline->LeadFrames == 0;
			}
		}
		bGuardedAllRound &= Fight.GetCombatants()[0].bGuarding;
		Fight.StepFrame();
	}
	TestTrue(TEXT("o turno do Spirit é um passo só, sem golpe nem caminhada"), bSawSpirit);
	TestTrue(TEXT("a postura vale a rodada inteira"), bGuardedAllRound);
	// O AP: 10 + 32 do Spirit + o de cada golpe que ele tomou do monstro na rodada (max(1, dano x 100 / HP máx), o "spirit gauge
	// fill" do original)
	int32 DamageAP = 0;
	for (const FJRPGBattleEvent& Event : Fight.GetEvents())
	{
		if (Event.Type == EJRPGBattleEventType::Damage && Event.TargetSlot == 0 && Event.Value > 0)
		{
			DamageAP += FMath::Max(1, static_cast<int32>(static_cast<int64>(Event.Value) * 100 / Fight.GetCombatants()[0].MaxHP));
		}
	}
	TestEqual(TEXT("o Spirit rende 32 de AP (mais o dos golpes tomados)"), Fight.GetCombatants()[0].AP,
		FMath::Min(42 + DamageAP, Fight.GetCombatants()[0].MaxAP));
	TestEqual(TEXT("a rodada 2 começou"), Fight.GetState().Round, 2);
	TestFalse(TEXT("a postura acabou na virada"), Fight.GetCombatants()[0].bGuarding);
	TestEqual(TEXT("o gauge estendido na rodada seguinte"), Fight.GetCombatants()[0].CommandGauge, 232);

	// Uma rodada de Attack: a seguinte volta ao gauge normal
	TestTrue(TEXT("o Attack da rodada 2"), Fight.SubmitCommand(Attack(0, 1)));
	TestFalse(TEXT("o Attack desfaz a postura"), Fight.GetCombatants()[0].bGuarding);
	for (int32 Frames = 0; Frames < 5000 && Fight.GetState().Round == 2 && !Fight.IsFinished(); ++Frames)
	{
		Fight.StepFrame();
	}
	TestEqual(TEXT("a rodada 3 começou"), Fight.GetState().Round, 3);
	TestEqual(TEXT("o gauge normal depois de uma rodada sem Spirit"), Fight.GetCombatants()[0].CommandGauge, 160);
	return true;
}

// --- Vantagem de formação (FUN_80051D84) ------------------------------------------------------

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGBattleFormationAdvantageTest, "JRPG.Battle.FormationAdvantage", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGBattleFormationAdvantageTest::RunTest(const FString& Parameters)
{
	// O sorteio: a = p + rand % (2|p - e|), b = e + rand % (2|a - e|), e o 1 em 16 só do lado que ganhou
	{
		FSequenceDraw Draw({ 0, 0, 0 });
		TestEqual(TEXT("party mais rápida, o 1 em 16 passa: surpresa"),
			UBattleFormulas::RollFormationAdvantage({ 100 }, { 50 }, false, [&Draw]() { return Draw(); }), 2);
		TestEqual(TEXT("três sorteios (dois espalhamentos e o 1 em 16)"), Draw.Count, 3);
	}
	{
		FSequenceDraw Draw({ 0, 0, 1 });
		TestEqual(TEXT("o 1 em 16 falha: nada"), UBattleFormulas::RollFormationAdvantage({ 100 }, { 50 }, false, [&Draw]() { return Draw(); }), 0);
	}
	{
		FSequenceDraw Draw({ 0, 0, 32 });
		TestEqual(TEXT("inimigos mais rápidos, 32 % 16 == 0: pelas costas"),
			UBattleFormulas::RollFormationAdvantage({ 50 }, { 100 }, false, [&Draw]() { return Draw(); }), 1);
	}
	{
		// a = 50 + 60 = 110 passa o e = 100: o espalhamento de b é em torno do a (2 * 10 = 20), b = 100 + 19 = 119 > a
		FSequenceDraw Draw({ 60, 19, 0 });
		TestEqual(TEXT("o espalhamento de b é em torno do a sorteado"),
			UBattleFormulas::RollFormationAdvantage({ 50 }, { 100 }, false, [&Draw]() { return Draw(); }), 1);
	}
	{
		FSequenceDraw Draw({ 7 });
		TestEqual(TEXT("SPD igual: sem espalhamento nem vantagem"), UBattleFormulas::RollFormationAdvantage({ 80, 120 }, { 100 }, false,
			[&Draw]() { return Draw(); }), 0);
		TestEqual(TEXT("e nenhum sorteio"), Draw.Count, 0);
	}
	{
		FSequenceDraw Draw({ 0, 0, 5 });
		TestEqual(TEXT("forçado: pelas costas mesmo com a party mais rápida"),
			UBattleFormulas::RollFormationAdvantage({ 100 }, { 50 }, true, [&Draw]() { return Draw(); }), 1);
		TestEqual(TEXT("os dois espalhamentos são gastos igual"), Draw.Count, 2);
	}

	// Pelas costas: a party não comanda na rodada 1, só os monstros agem; a rodada 2 pede os comandos
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Hero(1, TEXT("Noa"), 100000, 100, 50), Foe(2, TEXT("a"), 100000, 100, 80) }, 1, false, 1);
		TestEqual(TEXT("pelas costas"), Fight.GetState().FormationAdvantage, 1);
		TestTrue(TEXT("a party está emboscada na rodada 1"), Fight.IsPartyAmbushedThisRound());
		TestEqual(TEXT("a rodada 1 já executa, sem comando"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Execution);
		TestFalse(TEXT("um comando da party é recusado"), Fight.SubmitCommand(Attack(0, 2)));
		for (int32 Frames = 0; Frames < 5000 && Fight.GetState().Round == 1 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestTrue(TEXT("na rodada 1 só o monstro agiu"), ActionOrder(Fight) == TArray<int32>({ 2 }));
		TestEqual(TEXT("a rodada 2 começou"), Fight.GetState().Round, 2);
		TestEqual(TEXT("a rodada 2 pede os comandos"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Commands);
		TestEqual(TEXT("quem digita é o herói 0"), Fight.GetActiveSlot(), 0);
	}

	// Surpresa: a party comanda e age; os monstros perdem a rodada 1
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Foe(1, TEXT("a"), 100000, 100, 80) }, 1, false, 2);
		TestEqual(TEXT("a rodada 1 pede os comandos"), (int32)Fight.GetState().Stage, (int32)EJRPGBattleStage::Commands);
		TestTrue(TEXT("o comando"), Fight.SubmitCommand(Attack(0, 1)));
		for (int32 Frames = 0; Frames < 5000 && Fight.GetState().Round == 1 && !Fight.IsFinished(); ++Frames)
		{
			Fight.StepFrame();
		}
		TestTrue(TEXT("na rodada 1 só o herói agiu"), ActionOrder(Fight) == TArray<int32>({ 0 }));
	}

	// A luta roteirizada nunca tem vantagem, nem forçada; o sorteio (-1) dá 0, 1 ou 2
	{
		FFight Fight;
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 100), Foe(1, TEXT("a"), 100000, 100, 80) }, 1, true, -1, true);
		TestEqual(TEXT("roteirizada: sem vantagem"), Fight.GetState().FormationAdvantage, 0);
	}
	{
		FFight Fight;
		Fight.RandOverride = []() { return 0; };
		Fight.Begin({ Hero(0, TEXT("Vahn"), 100000, 100, 50), Foe(1, TEXT("a"), 100000, 100, 100) }, 1, false, -1, true);
		TestEqual(TEXT("o sorteio com o forçado: pelas costas"), Fight.GetState().FormationAdvantage, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGScriptedFightTest, "JRPG.Encounter.ScriptedFight", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGScriptedFightTest::RunTest(const FString& Parameters)
{
	if (!UCoreSubsystem::ResolveDataTable(TEXT("DT_Bosses")) || !UCoreSubsystem::ResolveDataTable(TEXT("DT_Enemies")))
	{
		AddInfo(TEXT("sem o DT_Bosses / DT_Enemies: nada a testar"));
		return true;
	}
	auto Scripted = [](const TArray<FName>& Keys)
	{
		TArray<FJRPGEncounterCombatant> Enemies;
		for (const FName Key : Keys)
		{
			Enemies.AddDefaulted_GetRef().EnemyKey = Key;
		}
		return UJRPGEncounterLibrary::ResolveScriptedFight(Enemies);
	};
	// O byte de cabeçalho das formações do disco
	TestTrue(TEXT("Xain"), Scripted({ TEXT("xain") }));
	TestTrue(TEXT("Koru (não é bIsBoss)"), Scripted({ TEXT("koru") }));
	TestTrue(TEXT("a dupla de Viguro"), Scripted({ TEXT("viguro"), TEXT("viguro") }));
	TestTrue(TEXT("Golem"), Scripted({ TEXT("golem") }));
	TestTrue(TEXT("a dupla de Kemaro"), Scripted({ TEXT("kemaro"), TEXT("kemaro") }));
	TestFalse(TEXT("Lapis"), Scripted({ TEXT("lapis") }));
	TestFalse(TEXT("a Queen Bee"), Scripted({ TEXT("queen_bee") }));
	TestFalse(TEXT("um Kemaro do sorteio"), Scripted({ TEXT("kemaro") }));
	TestFalse(TEXT("o Dark Ogre do mapa, que tem linha do Muscle Dome"), Scripted({ TEXT("dark_ogre") }));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGRandomEncounterCounterTest, "JRPG.Encounter.RandomCounter", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGRandomEncounterCounterTest::RunTest(const FString& Parameters)
{
	// O sorteio do contador (FUN_801DDF48): 0x3ce + A % 0x1e7 - B % 0x1e7, de 488 a 1460
	TestEqual(TEXT("centro"), UJRPGEncounterLibrary::RerollEncounterCounter(0, 0), 974);
	TestEqual(TEXT("mínimo"), UJRPGEncounterLibrary::RerollEncounterCounter(0, 486), 488);
	TestEqual(TEXT("máximo"), UJRPGEncounterLibrary::RerollEncounterCounter(486, 0), 1460);
	TestEqual(TEXT("o módulo dá a volta"), UJRPGEncounterLibrary::RerollEncounterCounter(487, 487), 974);
	TestEqual(TEXT("módulo sem sinal"), UJRPGEncounterLibrary::RerollEncounterCounter(-1, 0), 974 + static_cast<int32>(0xFFFFFFFFu % 487u));

	// A entrada no mapa: abaixo de 487 ganha metade de um sorteio; de 487 para cima passa como está
	TestEqual(TEXT("top-up abaixo de 487"), UJRPGEncounterLibrary::TopUpEncounterCounter(100, 0, 0), 100 + 487);
	TestEqual(TEXT("487 passa"), UJRPGEncounterLibrary::TopUpEncounterCounter(487, 0, 0), 487);

	// Um passo: desconta; em <= 0 dispara
	int32 Counter = 40;
	TestFalse(TEXT("40 - 16 não dispara"), UJRPGEncounterLibrary::StepEncounterCounter(Counter, 16));
	TestEqual(TEXT("fica 24"), Counter, 24);
	TestFalse(TEXT("24 - 16 não dispara"), UJRPGEncounterLibrary::StepEncounterCounter(Counter, 16));
	TestTrue(TEXT("8 - 16 dispara"), UJRPGEncounterLibrary::StepEncounterCounter(Counter, 16));
	Counter = 16;
	TestTrue(TEXT("exatamente 0 dispara"), UJRPGEncounterLibrary::StepEncounterCounter(Counter, 16));
	Counter = 5;
	TestFalse(TEXT("taxa 0 não desconta"), UJRPGEncounterLibrary::StepEncounterCounter(Counter, 0));
	TestEqual(TEXT("taxa 0 deixa o contador"), Counter, 5);
	Counter = 0;
	TestTrue(TEXT("contador em 0 dispara até com taxa 0"), UJRPGEncounterLibrary::StepEncounterCounter(Counter, 0));

	// A taxa baixa da zona
	TestEqual(TEXT("sem a flag"), UJRPGEncounterLibrary::ScaleEncounterRate(17, false, 50), 17);
	TestEqual(TEXT("metade, para baixo"), UJRPGEncounterLibrary::ScaleEncounterRate(17, true, 50), 8);
	TestEqual(TEXT("0%"), UJRPGEncounterLibrary::ScaleEncounterRate(17, true, 0), 0);

	// O passo: um tile vizinho (diagonal também); pular dois tiles não é passo
	TestTrue(TEXT("vizinho"), UJRPGEncounterLibrary::IsEncounterStep(FIntPoint(3, 3), FIntPoint(4, 3)));
	TestTrue(TEXT("diagonal"), UJRPGEncounterLibrary::IsEncounterStep(FIntPoint(3, 3), FIntPoint(2, 4)));
	TestFalse(TEXT("parado"), UJRPGEncounterLibrary::IsEncounterStep(FIntPoint(3, 3), FIntPoint(3, 3)));
	TestFalse(TEXT("pulo (porta, warp)"), UJRPGEncounterLibrary::IsEncounterStep(FIntPoint(3, 3), FIntPoint(5, 3)));
	return true;
}

// O rosto e a mão trocada do quadro do clip (DT_HeroClipTracks), com números do SwingL e da Victory1 da Noa
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGHeroClipTracksTest, "JRPG.Battle.HeroClipTracks", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGHeroClipTracksTest::RunTest(const FString& Parameters)
{
	const auto Key = [](int32 X, int32 Y, int32 Start, int32 End)
	{
		FJRPGFaceKey Out;
		Out.ShiftX = X;
		Out.ShiftY = Y;
		Out.Start = Start;
		Out.End = End;
		return Out;
	};
	const TArray<FJRPGFaceKey> Eyes = { Key(184, 120, 3, 37), Key(120, 152, 38, 254) };
	TestEqual(TEXT("antes do trecho: neutro"), FJRPGHeroClipTrackData::FaceShiftAt(Eyes, 2), FIntPoint::ZeroValue);
	TestEqual(TEXT("o primeiro quadro conta"), FJRPGHeroClipTrackData::FaceShiftAt(Eyes, 3), FIntPoint(184, 120));
	TestEqual(TEXT("o último quadro conta"), FJRPGHeroClipTrackData::FaceShiftAt(Eyes, 37), FIntPoint(184, 120));
	TestEqual(TEXT("o trecho seguinte"), FJRPGHeroClipTrackData::FaceShiftAt(Eyes, 38), FIntPoint(120, 152));
	TestEqual(TEXT("dois valendo: fica o último"), FJRPGHeroClipTrackData::FaceShiftAt({ Key(1, 1, 0, 9), Key(2, 2, 5, 9) }, 5), FIntPoint(2, 2));
	TestEqual(TEXT("sem linha: neutro"), FJRPGHeroClipTrackData::FaceShiftAt({}, 0), FIntPoint::ZeroValue);

	const TArray<FIntPoint> Hand = { FIntPoint(8, 13) };
	TestFalse(TEXT("quadro 7: a mão de sempre"), FJRPGHeroClipTrackData::IsHandSwapped(Hand, 7));
	TestTrue(TEXT("quadro 8: a outra"), FJRPGHeroClipTrackData::IsHandSwapped(Hand, 8));
	TestTrue(TEXT("quadro 13: a outra"), FJRPGHeroClipTrackData::IsHandSwapped(Hand, 13));
	TestFalse(TEXT("quadro 14: volta"), FJRPGHeroClipTrackData::IsHandSwapped(Hand, 14));
	TestFalse(TEXT("clip sem janela"), FJRPGHeroClipTrackData::IsHandSwapped({}, 0));
	return true;
}

// Cada atributo lê a coluna dele na DT_Items (o equipamento e as Waters somam por aqui)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGItemStatBonusTest, "JRPG.Items.StatBonus", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGItemStatBonusTest::RunTest(const FString& Parameters)
{
	FItemData Item;
	TestEqual(TEXT("item vazio não soma nada"), Item.GetStatBonus(TEXT("SPD")), 0);
	Item.MaxHP = 1;
	Item.MaxMP = 2;
	Item.AttackBonus = 3;
	Item.UDF = 4;
	Item.LDF = 5;
	Item.SPD = 6;
	Item.INT = 7;
	Item.AGL = 8;
	int32 Expected = 0;
	for (const TCHAR* Stat : { TEXT("HP"), TEXT("MP"), TEXT("ATK"), TEXT("UDF"), TEXT("LDF"), TEXT("SPD"), TEXT("INT"), TEXT("AGL") })
	{
		TestEqual(Stat, Item.GetStatBonus(FName(Stat)), ++Expected);
	}
	TestEqual(TEXT("atributo que não existe"), Item.GetStatBonus(TEXT("XYZ")), 0);
	return true;
}

/** O golpe antes do SpecialStarter é o que quebra o escudo de quem defende. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FJRPGFramesToSpecialStarterTest, "JRPG.Battle.FramesToSpecialStarter", JRPG_BATTLE_TEST_FLAGS)
bool FJRPGFramesToSpecialStarterTest::RunTest(const FString& Parameters)
{
	// Golpe, golpe, concentração, Art de dois golpes
	FJRPGActionTimeline Timeline;
	const EJRPGActionStepKind Kinds[] = { EJRPGActionStepKind::Swing, EJRPGActionStepKind::Swing, EJRPGActionStepKind::SpecialStarter, EJRPGActionStepKind::Art };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(Kinds); ++Index)
	{
		FJRPGActionStep& Step = Timeline.Steps.AddDefaulted_GetRef();
		Step.Kind = Kinds[Index];
		Step.StartFrame = Index * 40;
	}
	const int32 HitSteps[] = { 0, 1, 3, 3 };
	const int32 HitFrames[] = { 20, 60, 130, 150 };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(HitSteps); ++Index)
	{
		FJRPGActionHit& Hit = Timeline.Hits.AddDefaulted_GetRef();
		Hit.StepIndex = HitSteps[Index];
		Hit.Frame = HitFrames[Index];
	}
	TestEqual(TEXT("outro golpe vem antes da concentração"), Timeline.FramesToSpecialStarter(0), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("o último antes da concentração"), Timeline.FramesToSpecialStarter(1), 20);
	TestEqual(TEXT("golpe da Art"), Timeline.FramesToSpecialStarter(2), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("o último da ação"), Timeline.FramesToSpecialStarter(3), static_cast<int32>(INDEX_NONE));
	TestEqual(TEXT("golpe que não existe"), Timeline.FramesToSpecialStarter(9), static_cast<int32>(INDEX_NONE));
	return true;
}

} // namespace JRPGBattleTests

#endif // WITH_DEV_AUTOMATION_TESTS
