# ClassicAI: coverage of the specification

Section numbers refer to the computer opponent specification (`heroes3-ai-report.html`).
Code in `core/` is free of game headers and tested by `classicaitest`; `adapter/` connects it to VCMI.

## Status

| Section | Content | State | Code |
|---|---|---|---|
| 2.1, 2.11 | hex geometry, combat path search | done | `Hex`, `CombatPath` |
| 2.2 - 2.10, 2.12 | hits, damage, combat value, context, exchange, targets, move order, morale and luck | done | `CombatModel` |
| 3.2 | retreat | partial, see gaps | `LookAhead` |
| 3.3 | look-ahead | done | `LookAhead` |
| 4.1 - 4.6 | shooters, threat map, attack hex, melee, placement, machines | done, berserk is left to the game | `Shooter`, `ThreatMap`, `Melee`, `Machines` |
| 4.7 | creature spells | missing | |
| 5.1 - 5.5, 5.6 | hero spells | partial, see gaps | `Spells` |
| 5.8 | success chance | taken from VCMI | `SpellReader` |
| 6 | quick combat, battle value, army order | missing | |
| 7 - 11 | kingdom AI | missing | |
| 12.3 | spell value | damage, enchantment, summoning and special classes | `SpellWorth` |
| 12.1, 12.2, 12.4 - 12.6 | hero, skill and artifact values | missing | |

`ClassicAI` can be selected as battle AI only. There is no adventure map AI yet.

## Gaps in the covered sections

- Retreat: the victory condition "defeat hero" is not checked; artifacts count with half their gold price, as `relicWorth` is missing.
- Spells: no Teleport, Sacrifice, Berserk, Hypnotize or Dispel. Cure values only the healing and Anti-Magic only the protection, the value of removed effects (`cancel`) is missing.
- Slayer is valued against level 7 creatures regardless of mastery.
- There is no settings file yet, the constants of the specification are fixed in the code.
- Not every quirk and constant has a test of its own yet.

## Deviations because VCMI rules apply

| Topic | Deviation |
|---|---|
| Damage estimate (2.3) | `battleEstimateDamage`, so VCMI rounding and additional modifiers |
| Shooting, retaliation, speed, accessibility, gate | state of the VCMI battle |
| Spell exclusions, immunities, damage modifiers | VCMI spell mechanics |
| Spell mastery values | read from the VCMI spell configuration |
| Tower damage (4.6) | VCMI estimate instead of archers times 3 |
| Destinations the game does not allow | the stack takes the allowed part of the way, otherwise it defends |

The hero of the enemy is read from the battle data, as the specification uses his spells and mana.

## Game settings for computer players

All default to the behaviour of VCMI. Only `heroes.aiExplorerMovementBonus` has an effect so far.
`combat.aiArrangesArmy`, `combat.aiBadMoraleIgnoreChance`, `combat.aiBattlesQuickResolve`,
`combat.quickResolveAfterRounds` and `combat.quickResolveLoserTakesArtifacts` are declared but not implemented.
