"""Extract every weapon's gameplay properties, as the unmodified game uses them, into docs/.

    python tools/weapon_properties.py            write docs/weapon-properties.md and .csv

Sources, all in the game's folder:
  - KellerGame\\Config\\PCKellerWeaponsConfig.ini, the weapon values the game shipped with. The other
    copies (KellerWeaponsConfig.ini, which the game loads, and DefaultWeaponsConfig.ini, which it is
    regenerated from) can be edited by players and rewritten by the game, so they aren't used.
  - OVERRIDES below: values the game's own code puts over the ini's at startup.
  - The shared damage, accuracy, health and difficulty configs, from the GameConfig packages, over
    their class defaults in Engine.u.

Animation, sound, view model and controller rumble settings are left out.
"""
import csv
import os
import re
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hr import game_dir
from upk import Package

DOCS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'docs')

# Hardcoded in a startup function of R6Vegas2_Game.exe (Steam build), at RVA 0x38CE7E - 0x38D567, which
# looks up each config class by name and writes these over what the ini said. Probably a patch's
# balance changes. (It also sets XM26LSS's recoil menu bar.)
def _sniper(near, far):
    return {'m_iDamageAt0M': near, 'm_iDamageAt5M': far, 'm_iDamageAt20M': far, 'm_iDamageAt50M': far}


OVERRIDES = {
    'AssaultAKS74U': {'m_iFireRateBurst': 750},
    'AssaultFNC': {'m_iFireRateBurst': 700},
    'AssaultFamas': {'m_iFireRateBurst': 800},
    'SubUMP45': {'m_iFireRateBurst': 780},
    'Shotgun500Tactical': {'m_iFireRateSingle': 70},
    'Shotgun870MCS': {'m_iFireRateSingle': 60},
    'ShotgunXM26LSS': {'m_iRecoilMenuStat': 1},
    'LMGMK46': {'m_fBaseAccuracy': 70},
    'LMG21E': {'m_fBaseAccuracy': 80},
    'LMGM249SPW': {'m_fBaseAccuracy': 70},
    'LMGMG36': {'m_fBaseAccuracy': 70},
    'FixedLMGM249': {'m_fBaseAccuracy': 80},
    'FixedLMGChopper': {'m_fBaseAccuracy': 80},
    'SniperPSG1': _sniper(90, 115),
    'SniperM40A1': _sniper(90, 135),
    'SniperSV98': _sniper(90, 150),
    'SniperScoutTactical': _sniper(90, 130),
    'SniperSR25SD': _sniper(90, 115),
    'SniperL96ArticWarfare': _sniper(90, 150),
}

CLASSES = [('Pistol', 'Pistols'), ('Sub', 'Submachine guns'), ('Assault', 'Assault rifles'),
           ('LMG', 'Light machine guns'), ('Shotgun', 'Shotguns'), ('Sniper', 'Sniper rifles'),
           ('FixedLMG', 'Mounted guns')]

# Not gameplay, or only about how things look and sound.
LEFT_OUT = re.compile(r'Mesh|IK|Offset|FixPose|Radius|Blend|RealAnim|Icon|Blur|Look|Rumble|JogOffset|'
                      r'm_fRecoilAnimation|UpdateAmmoTimer|PuttingSuppressor|CriticalAmmo|WeaponAlwaysReady')

# The document's tables: title, notes, columns (heading, property or function of the weapon).
def rpm(w):
    """R6Weapon.GetRealFireRate: m_iRealFireRate if set, or else the higher of the other two."""
    return w.get('m_iRealFireRate') or max(w.get('m_iFireRateSingle', 0), w.get('m_iFireRateBurst', 0))


def modes(w):
    names = ['auto', '2-burst', '3-burst', 'single']
    return ', '.join(n for n, on in zip(names, w['m_fireModeAvailability']) if on == 'true') or '-'


def attachments(w):
    names = {'Laser': 'laser', 'HighCapacityMag': 'mag', 'RecoilControlStock': 'stock', 'ReflexSights': 'reflex',
             'RifleScope': 'rifle scope', 'ACOGScope': 'ACOG', 'SniperScopeA': '6x', 'SniperScopeB': '12x',
             'SniperScopeC': '6-12x'}
    slots = [w[k].replace('EAttachment_', '') for k in ('m_eAttachmentBuiltIn', 'm_eAttachmentOption1',
             'm_eAttachmentOption2', 'm_eAttachmentOption3', 'm_eAttachmentOption4')]
    return ', '.join(names.get(s, s) for s in slots if s != 'None') or '-'


def reload_time(kind):
    def get(w):
        if 'm_fChamberReloadTime' in w:
            end = w['m_fEndChamberReload%sTime' % kind]
            return '%g + %g/shell + %g' % (w['m_fStartChamberReloadTime'], w['m_fChamberReloadTime'], end)
        return w.get({'Empty': 'm_fReloadEmptyTime', 'Tactical': 'm_fReloadTacticTime'}[kind], '-')
    return get


TABLES = [
    ('Damage', 'Per bullet (per pellet for shotguns), before any multiplier. The game goes in a straight line from '
     'each distance to the next; past 50 m the last value holds. "Suppressed" multiplies it.',
     [('0 m', 'm_iDamageAt0M'), ('5 m', 'm_iDamageAt5M'), ('20 m', 'm_iDamageAt20M'), ('50 m', 'm_iDamageAt50M'),
      ('Suppressed', 'm_fSuppressorDamageModifier'), ('Penetration, first drop', 'm_fPenetrationInitialDropFactor'),
      ('Penetration, drop', 'm_fPenetrationDropFactor')]),
    ('Fire rate, magazine, reload', 'Fire rate in rounds a minute, times in seconds. Tactical = with a round '
     'still chambered.',
     [('RPM', rpm), ('Modes', modes), ('Magazine', 'm_iNormalMagSize'), ('High-cap', 'm_iHighCapacityMagSize'),
      ('Tactical reload', reload_time('Tactical')), ('Empty reload', reload_time('Empty')),
      ('Attachments', attachments), ('Suppressor', 'm_bSupportsSoundSuppressor')]),
    ('Spread: firing', 'Angles in game units (182 = 1 degree). "Base" is with the gun at rest; each shot adds "Per '
     'shot", up to "Max", and the added part fades to 0 over "Recovery" seconds after the last shot. The pattern '
     'columns are the shotguns\' pellet pattern.',
     [('Base', 'm_iInitialBulletSpread'), ('Per shot', 'm_fBulletSpreadPerBullet'), ('Max', 'm_iMaxBulletSpread'),
      ('Recovery', 'm_fBulletSpreadRecoveryTime'), ('Pattern min', 'm_fBulletSpreadPatternMinAngle'),
      ('Pattern mid', 'm_fBulletSpreadPatternMidAngle'), ('Pattern max', 'm_fBulletSpreadPatternMaxAngle'),
      ('Outer pellets', 'm_fBulletSpreadPatternZoneBProbability')]),
    ('Spread: moving, turning, blind fire', 'Added to the firing spread. "Move" goes from its min to its max '
     'between the two speeds (Unreal units a second), "Turn" between the two turn rates (game units a second); '
     'below the lower one nothing is added. "Ease" is how fast it settles once you slow down (it always builds up '
     'at 5). Leaning out of cover, the moving part is at least "Leaning out".',
     [('Move min', 'm_iMovementBulletSpreadMinSpread'), ('Move max', 'm_iMovementBulletSpreadMaxSpread'),
      ('Speed min', 'm_fMovementBulletSpreadMinMoveSpeed'), ('Speed max', 'm_fMovementBulletSpreadMaxMoveSpeed'),
      ('Ease', 'm_fMovementBulletSpreadInterpSpeed'), ('Leaning out', 'm_iPeekTransitionBulletSpread'),
      ('Turn min', 'm_iRotationBulletSpreadMinSpread'), ('Turn max', 'm_iRotationBulletSpreadMaxSpread'),
      ('Turn rate min', 'm_iRotationBulletSpreadMinRotSpeed'), ('Turn rate max', 'm_iRotationBulletSpreadMaxRotSpeed'),
      ('Turn ease', 'm_fRotationBulletSpreadInterpSpeed'), ('Blind fire', 'm_iBlindFireMinBulletSpreadAngle'),
      ('Blind fire x', 'm_fBlindFireBulletSpreadModifier')]),
    ('Recoil', 'Angles in game units (182 = 1 degree), times in seconds. Each shot kicks the view by a random '
     'amount between min and max, which then recovers. "Climb" is the steady rise during automatic fire: its '
     'acceleration (units/s^2) and top speed (units/s).',
     [('Yaw min', 'm_fRecoilYawMin'), ('Yaw max', 'm_fRecoilYawMax'), ('Yaw recovery', 'm_fRecoilYawRecoveryTime'),
      ('Pitch min', 'm_fRecoilPitchMin'), ('Pitch max', 'm_fRecoilPitchMax'),
      ('Pitch recovery', 'm_fRecoilPitchRecoveryTime'), ('Climbs', 'm_bRecoilModifyPitch'),
      ('Climb accel', 'm_fRecoilModifyPitchAccel'), ('Climb speed', 'm_fRecoilModifyPitchMaxSpeed')]),
    ('Recoil multipliers', 'They multiply together. The sight\'s applies while aimed in, and to the kick only: '
     'the climb takes just the suppressor\'s and the stock\'s.',
     [('Suppressor', 'm_fRecoilSuppressorModifier'), ('Recoil stock', 'm_fRecoilControlStockModifier'),
      ('Iron sights', 'm_fRecoilIronSightsModifier'), ('Reflex', 'm_fRecoilReflexSightsModifier'),
      ('Rifle scope', 'm_fRecoilRifleScopeModifier'), ('ACOG', 'm_fRecoilACOGScopeModifier'),
      ('Sniper scope', 'm_fRecoilSniperScopeModifier'), ('Blind fire', 'm_fRecoilBlindFireMod')]),
    ('Auto-aim ("accuracy")', 'What the game calls accuracy sets the size of the auto-aim circle, not where '
     'bullets go.',
     [('Allowed', 'm_bAllowAutoAim'), ('Base', 'm_fBaseAccuracy'), ('Moving', 'm_fWalkingModifier'),
      ('Crouched', 'm_fCrouchModifier'), ('Laser', 'm_fLaserAccuracyModifier'),
      ('Blind fire', 'm_fBlindFireAutoAimModifier')]),
    ('Reserve ammo and menu bars', 'Reserve pools by difficulty, without the magazine in the gun, then the bars '
     'the weapon menu shows, which nothing derives from the real values.',
     [('Unlimited', 'm_bUnlimitedAmmo'), ('Casual', 'm_iMaxAmmunitionCasual'), ('Normal', 'm_iMaxAmmunitionNormal'),
      ('Realistic', 'm_iMaxAmmunitionRealistic'), ('Damage bar', 'm_iDamageMenuStat'),
      ('Recoil bar', 'm_iRecoilMenuStat'), ('Accuracy bar', 'm_iAccuracyMenuStat'),
      ('Fire rate bar', 'm_iRateOfFireMenuStat')]),
]


def parse(text):
    """An ini value: a number (the game accepts 0.30f) or the text."""
    text = text.strip().strip('"')
    try:
        return float(re.sub(r'(?<=[\d.])f$', '', text))
    except ValueError:
        return text


def load_weapons(config_dir):
    weapons, current = {}, None
    with open(os.path.join(config_dir, 'PCKellerWeaponsConfig.ini'), encoding='latin-1') as f:
        for line in f:
            line = line.strip()
            section = re.match(r'\[(.+)\]$', line)
            if section:
                name = re.match(r'R6Game\.ConfigR6(\w+)$', section.group(1))
                current = weapons.setdefault(name.group(1), {}) if name else None
            elif current is not None and '=' in line and line[0] != ';':
                key, value = line.split('=', 1)
                value = parse(value)
                if key == 'm_fireModeAvailability':
                    current.setdefault(key, []).append(value)
                else:
                    current[key] = value
    for name, values in OVERRIDES.items():
        weapons[name].update(values)
    return weapons


def merged(defaults, own):
    """own over defaults, down through nested structs."""
    if not isinstance(defaults, dict) or not isinstance(own, dict):
        return defaults if own is None else own
    out = dict(defaults)
    for k, v in own.items():
        out[k] = merged(defaults.get(k), v)
    return out


def load_shared(game):
    engine = Package(os.path.join(game, 'KellerGame', 'Script', 'Engine.u'))
    shared = {}
    for kind, package in (('Damage', 'DamageConfig'), ('Accuracy', 'AccuracyConfig'), ('Health', 'HealthConfig'),
                          ('Difficulty', 'ConfigsManager')):
        cls = 'R6%sConfig' % kind
        p = Package(os.path.join(game, 'KellerGame', 'CookedPC', 'Packages', 'GameConfig', package + '.uppc'))
        own = next(r for r in p.find('') if p.class_name(r) == cls)
        shared[kind] = merged(engine.properties(next(engine.find('^Default__%s$' % cls))), p.properties(own))
    shared['zooms'] = engine.enum('EZoomType')
    return shared


def show(value):
    if isinstance(value, float):
        return '%g' % value
    return {'true': 'yes', 'false': '-'}.get(value, str(value))


def table(headings, rows):
    return '\n'.join(['| ' + ' | '.join(headings) + ' |', '|' + '---|' * len(headings)] +
                     ['| ' + ' | '.join(row) + ' |' for row in rows]) + '\n'


def class_of(name):
    return next(c for c, _ in CLASSES if name.startswith(c))


def weapon_table(weapons, columns):
    """One table for all weapons; columns where every weapon is the same go in a line under it."""
    def cell(w, column):
        value = column(w) if callable(column) else w.get(column, '-')
        return show(value)

    order = [(n, title) for cls, title in CLASSES for n in weapons if class_of(n) == cls]
    cells = {n: [cell(weapons[n], c) for _, c in columns] for n, _ in order}
    vary = [i for i in range(len(columns)) if len({cells[n][i] for n, _ in order}) > 1]
    rows, last = [], None
    for name, title in order:
        if title != last:
            rows.append(['**%s**' % title] + [''] * len(vary))
            last = title
        marks = OVERRIDES.get(name, {})
        rows.append([name[len(class_of(name)):]] +
                    [cells[name][i] + ('\\*' if columns[i][1] in marks or
                                       (columns[i][1] is rpm and any('FireRate' in k for k in marks)) else '')
                     for i in vary])
    out = table(['Weapon'] + [columns[i][0] for i in vary], rows)
    same = ['%s %s' % (columns[i][0], cells[order[0][0]][i]) for i in range(len(columns)) if i not in vary]
    if same:
        out += '\nThe same for every weapon: %s.\n' % ', '.join(same)
    return out


def shared_tables(s):
    damage, health, difficulty, accuracy = s['Damage'], s['Health'], s['Difficulty'], s['Accuracy']
    parts = ['Body', 'Head', 'Left arm', 'Right arm', 'Legs']  # EBoneArmsAndHead
    out = ['## Shared damage rules\n',
           'Damage is multiplied by where it lands, by who is hit:\n',
           table(['Hit on'] + parts,
                 [[label] + [show(damage[key][i]['m_fMultiplier']) for i in range(5)] for label, key in
                  (('Terrorist', 'm_damageMultipliersTerro'), ('Rainbow', 'm_damageMultipliersRainbow'),
                   ('Player, adversarial', 'm_damageMultipliersAdversarialPlayer'))]),
           'Damage taken in cover: player x%s, squad x%s, terrorists x%s. Hits by someone rappelling: x%s.\n' %
           tuple(show(damage[k]) for k in ('m_fTCNotExposedPlayerModifier', 'm_fTCNotExposedRainbowModifier',
                                           'm_fTCNotExposedTerroModifier', 'm_fRappellingDamageModifier')),
           'Health: terrorists %s by level, player %d, squad %d (both before the difficulty multiplier below), '
           'civilians and hostages %d.\n' %
           ('/'.join(str(health['m_aTerroMaxHealth'][i]['m_iHealth']) for i in range(4)),
            health['m_iMaxHealthPlayer'], health['m_iMaxHealthRainbow'], health['m_iMaxHealthCivil']),
           '## Difficulty multipliers\n']
    columns = [('Damage to terrorists', 'm_fDamageModifierTerro'), ('Player auto-aim', 'm_fFireAccuracyPlayer'),
               ('Recoil kick', 'm_fRecoil'), ('Recoil climb', 'm_fModifyPitchRecoil'),
               ('Player health', 'm_fMaxHealthPlayer'), ('Squad health', 'm_fMaxHealthRainbow')]
    out.append(table(['Difficulty'] + [c for c, _ in columns],
                     [[d] + [show(difficulty['m_' + d][k]) for _, k in columns] for d in ('Casual', 'Normal', 'Realistic')]))
    out += ['## Aiming\n', 'By what the player is aiming with, on top of each weapon\'s own values:\n',
            table(['Aiming', 'Spread x', 'Auto-aim circle x'],
                  [[s['zooms'][z['m_eZoomType']].replace('EZoom_', ''), show(z['m_fBulletSpreadModifier']),
                    show(z['m_fAutoAimRadiusModifier'])] for z in accuracy['m_ZoomModifiers']
                   if s['zooms'][z['m_eZoomType']] != 'EZoom_MAX']),
            'A laser multiplies a shotgun\'s pellet pattern by %s.\n' % show(accuracy['m_fShotgunWithLaserBulletSpreadMod'])]
    return '\n'.join(out)


INTRO = '''# Weapon properties

<!-- Generated by tools/weapon_properties.py. Edit the script, not this file. -->

Every weapon's gameplay values in the unmodified game (Steam build), before any House Rules change.
`weapon-properties.csv` has all of them under the game's own property names, including the few the tables
leave out (AI burst lengths, multiplayer ammo, weight). `python tools/weapon_properties.py` regenerates both.

The values are the config defaults of each weapon (`R6Game.ConfigR6<Weapon>`), so a feature can change
them live the way `AmmoPools` and `MagazineSizes` do.

**A value marked \\* isn't the one in the ini.** At startup the game's code writes its own numbers over
`KellerWeaponsConfig.ini` for 19 weapons: some fire rates, all sniper damage and the machine guns'
auto-aim. Editing those in the ini does nothing.

## How the values are used

Read from the game's code (`R6Weapon`'s native functions), for the player in single player:

- **Damage** = the distance's value x body part x suppressor x difficulty (against terrorists).
- **Spread** = (base + moving + turning + blind fire + shots fired) x aiming, capped at the weapon's max.
  The shot is then moved by a random amount, up to half the spread each way, sideways and up or down. The
  aiming multiplier applies at the hip too (0.6), so the AK47's first shot, 90, is at most 0.15 degrees off
  on each axis. Crouching doesn't matter.
- **Sniper rifles** ignore their base spread in the player's hands: it is 4000 from the
  hip, which their max of 2200 caps to 6 degrees off at most, and there is no spread at all when scoped, even
  while moving or firing fast.
- **Shotgun pellets**: 9 a shell. The first lands within half the pattern's min of the middle, on each axis. The
  next four land in the inner zone: from min to halfway towards mid. Each of the last four has the "Outer
  pellets" chance of landing in the outer zone instead: from mid to halfway towards max.
- **Recoil kick** is a random yaw and pitch each shot, replacing what's left of the last one. Yaw changes
  sides from shot to shot while it hasn't recovered; after a full recovery it goes to the same side again.
  Difficulty and blind fire multiply it.
- **Recoil climb** speeds up while automatic fire goes on and stops with it. Aiming down any sight leaves it
  as it is.
- **Accuracy** (`m_fBaseAccuracy`) only sets the auto-aim radius, as do the difficulty's accuracy and the
  laser's multiplier. None of them change the bullet spread.

Not traced in the code: how the penetration factors are applied, whether auto-aim acts on mouse input,
and what `m_fAccuracyMultiplier`, `m_fHalfAccuracyDistance` and `m_fZeroAccuracyDistance` do (they look
like the AI's).

'''


def main():
    game = game_dir()
    weapons = load_weapons(os.path.join(game, 'KellerGame', 'Config'))
    shield = weapons.pop('Shield')  # fires the player's pistol; its own values are unused
    keys = []
    for w in weapons.values():
        keys += [k for k in w if k not in keys and not LEFT_OUT.search(k)]
    os.makedirs(DOCS, exist_ok=True)
    order = sorted(weapons, key=lambda n: [c for c, _ in CLASSES].index(class_of(n)))
    with open(os.path.join(DOCS, 'weapon-properties.csv'), 'w', newline='', encoding='utf-8') as f:
        out = csv.writer(f, lineterminator='\n')
        out.writerow(['weapon', 'class'] + keys)
        for name in order:
            w = weapons[name]
            out.writerow([name, class_of(name)] +
                         [modes(w) if k == 'm_fireModeAvailability' else
                          ('%g' % w[k] if isinstance(w.get(k), float) else w.get(k, '')) for k in keys])
    text = INTRO
    for title, notes, columns in TABLES:
        text += '## %s\n\n%s\n\n%s\n' % (title, notes, weapon_table(weapons, columns))
    text += shared_tables(load_shared(game))
    with open(os.path.join(DOCS, 'weapon-properties.md'), 'w', newline='\n', encoding='utf-8') as f:
        f.write(text)
    print('%d weapons, %d properties each at most, written to %s' % (len(weapons), len(keys), DOCS))


if __name__ == '__main__':
    main()
