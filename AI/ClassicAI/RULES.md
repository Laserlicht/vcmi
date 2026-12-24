# ClassicAI: coverage of the specification

Section numbers refer to the computer opponent specification (`heroes3-ai-report.html`).
Code in `core/` is free of game headers and tested by `classicaitest`; `adapter/` connects it to VCMI.

## Status

The battle AI (sections 2 to 5) and quick combat (section 6) are complete. The adventure map AI is not
started, so `ClassicAI` can be selected as battle AI only.

| Section | Content | State | Code |
|---|---|---|---|
| 2.1, 2.11 | hex geometry, combat path search | done | `Hex`, `CombatPath` |
| 2.2 - 2.10, 2.12 | hits, damage, combat value, context, exchange, targets, move order, morale and luck | done | `CombatModel` |
| 3.1 - 3.3 | difficulty, computer morale, retreat, look-ahead | done | `LookAhead`, game setting |
| 4.1 - 4.6 | shooters, threat map, attack hex, melee, placement, machines | done, berserk is left to the game | `Shooter`, `ThreatMap`, `Melee`, `Machines` |
| 4.7 | creature spells | done, Enchanters are handled by the game | `CreatureSpells` |
| 5 | hero spells | done | `Spells` |
| 6.1 - 6.3 | quick combat model | done | `lib/battle/QuickBattle`, `QuickBattleSetup` |
| 6.4 | resolution by the model | done, by game settings | `server/battles/ComputerBattles.cpp` |
| 6.5 | value of a prospective battle | done, no caller yet as the kingdom AI is missing | `QuickBattle` |
| 6.6 | army order before battle | done, by game setting | `QuickBattle`, `ComputerBattles.cpp` |
| 7 - 11 | kingdom AI | missing | |
| 12.3, 12.5 | spell value, artifact value | the parts the battle AI reads | `SpellWorth`, `ArtifactValue` |
| 12.1, 12.2, 12.4, 12.6 | hero and skill values, equipping | missing | |

Parameters per difficulty are in `config/ai/classic/classicai-settings.json`, the artifact effects of
table 87 in `config/ai/classic/artifacts.json`. Mods may override both.

Not every quirk and constant has a test of its own.

## Simplifications

- A corpse as expected target (2.9) is not compared by its former move rank.
- The value of removed effects (5.5) recomputes the values of the stack from the effect, not from the game.
- Spell value (12.3) for artifacts uses direct damage spells only, so a longer duration is worth nothing.
- Quick combat applies immunities and damage reductions from the bonuses of a stack, not through the spell
  mechanics of the game. Magic terrain and cursed ground are not considered.
- Eagle Eye and necromancy after a quick combat follow VCMI, not the certain rules of 6.4.
- The round limit of 6.4 applies to every battle, as the server does not know whether it is displayed.

## Deviations because VCMI rules apply

| Topic | Deviation |
|---|---|
| Damage estimate (2.3) | `battleEstimateDamage`, so VCMI rounding and additional modifiers |
| Shooting, retaliation, speed, accessibility, gate | state of the VCMI battle |
| Spell exclusions, immunities, damage modifiers | VCMI spell mechanics |
| Spell mastery values | read from the VCMI spell configuration |
| Tower damage (4.6) | VCMI estimate instead of archers times 3 |
| Random spells of Genies and their candidates | the list and conditions of the VCMI action |
| Catapult without Ballistics | aimed by the game |
| Destinations the game does not allow | the stack takes the allowed part of the way, otherwise it defends |

The hero of the enemy is read from the battle data, as the specification uses his spells and mana.

## Game settings for computer players

All default to the behaviour of VCMI. The values of the specification are:

| Setting | Value | Section |
|---|---|---|
| `combat.aiBadMoraleIgnoreChance` | 25 | 3.1 |
| `combat.aiBattlesQuickResolve` | true | 6.4 |
| `combat.quickResolveAfterRounds` | 30 | 6.4 |
| `combat.quickResolveLoserTakesArtifacts` | true | 6.4 |
| `combat.aiArrangesArmy` | true | 6.6 |
| `heroes.aiExplorerMovementBonus` | 50 | 7.2 |

## Tests

`classicaitest` covers the rules without the game. `ClassicBattleAITest` and `ComputerBattleRulesTest` in
`vcmitest` play battles in the game: every action of the AI has to be accepted by the server.
