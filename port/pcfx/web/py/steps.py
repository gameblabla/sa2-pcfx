"""The converters the builder runs, in dependency order, as (script, arguments)."""
STEPS = (
    ('objects.py',), ('pack.py', '../../data/sa2/maps/zone_1/act_1/tilemaps', 'build/leaf.h'),
    ('screens.py', '-', '-'), ('acts.py', '-', '-'), ('actors.py',), ('title.py',), ('charsel.py',),
    ('coursesel.py',), ('menus.py',), ('race.py',), ('scenes.py',), ('sfx.py',),
)
