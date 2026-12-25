# ClassicAI: coverage of the specification

Section numbers refer to the computer opponent specification (`heroes3-ai-report.html`).
Code in `core/` is free of game headers and tested by `classicaitest`; `adapter/` connects it to VCMI.

## Status

The battle AI (sections 2 to 5), quick combat (section 6) and the kingdom AI (sections 7 to 12) are
implemented. `ClassicAI` can be selected as battle AI and as adventure map AI. The kingdom AI follows the
specification with the simplifications and deviations listed below.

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
| 6.5 | value of a prospective battle | done | `QuickBattle` |
| 6.6 | army order before battle | done, by game setting | `QuickBattle`, `ComputerBattles.cpp` |
| 7 | turn, hero order, town visit | done | `adventure/ClassicAdventureAI`, `Explorer`, `Kingdom` |
| 8 | prices, reserve, building, trading, gifts | done | `core/kingdom/Economy`, `adventure/Kingdom` |
| 9 | armies, recruiting, mage guild, hiring | done | `core/kingdom/Army`, `adventure/Recruiting` |
| 10 | danger, paths, targets, walking, Grail | done, see below | `core/kingdom/Targeting`, `adventure/Routes`, `Explorer` |
| 11 | object values and dialogs | done, see below | `adventure/Objects`, `ClassicAdventureAI` |
| 12.1 - 12.5 | hero, skill, spell and artifact values | done | `core/kingdom/SkillValue`, `adventure/Values`, `ArtifactReader` |
| 12.6 | equipping and exchanging | done | `adventure/Equipment` |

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
- The puzzle map (10.7) reads the piece images of the game data. With replaced images in another format
  there is no Grail guess.
- Scholar, Eagle Eye and commanders are handled by the game.
- The economic advantages of computer players (7.3) are VCMI's difficulty settings. Start resources and gold
  factor equal the specification; its weekly wood and ore bonus is slightly higher, see the settings table.
  The unscaled silo gold is not special cased.
- Objects that the specification does not name are valued by the rewards their configuration would give.
- A route is planned with the game pathfinding costs; a step the game would reject ends the walk.
- A boat is only built where the game allows it: at a shipyard or at a town dock that can be built. The
  priced sites without a shipyard of 10.2 do not exist.
- Diagonal costs, boarding, directions of entry and guard zones are those of the VCMI pathfinder.
- VCMI has no artifacts that are sold or need a skill, so their values of 11 are not used.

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

The kingdom AI reads other players, their heroes and towns from the game state, as the specification
computes danger, prey, threats and gifts from them.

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
| `heroes.aiMovementBonus` | `{"base": {"queen": 75, "king": 75}, "explorer": {"queen": 50, "king": 50}, "players": 6}` | 7.2 |
| `resources.weeklyBonusesAI` | VCMI's values, but wood and ore 300 (`queen`) and 425 (`king`) | 7.3 |

## Tests

`ClassicAdventureTest` in `vcmitest` covers equipping, exchanging, walking, flying over water, the enemy view,
recruiting on a town visit, Dimension Door, guarding a town, studying, special buildings and the puzzle images. Most of the
kingdom AI adapter has no test of its own; it was run in headless games of computer players.

`classicaitest` covers the rules without the game. `ClassicBattleAITest` and `ComputerBattleRulesTest` in
`vcmitest` play battles in the game: every action of the AI has to be accepted by the server.
