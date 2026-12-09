"""Check the authored inheritance that cannot be exercised by the CSV unit tests."""
import importlib.util
import json
from pathlib import Path
import re
import unittest

spec = importlib.util.spec_from_file_location('resources', Path(__file__).resolve().parents[1] / 'cbm_resources.py')
resources = importlib.util.module_from_spec(spec)
spec.loader.exec_module(resources)
TRIALS = resources.SUITE / 'Trials'
WORLD_ADDONS = resources.SUITE.parent / 'tools/world-addons/CatalinaBoatMixerPublicTrials.json'
SETTINGS = 'CBM_DeckTestComponent'
RECORDER = 'CBM_DeckViewRecorderComponent'


def world_entities(world):
    scene = resources.read_file(world)
    parent = resources.resource_path(scene[0].attributes['Parent']) if scene else None
    entities = world_entities(parent) if parent else []
    for layer in (world.parent / (world.stem + '_Layers')).glob('*.layer'):
        entities.extend(resources.read_file(layer))
    return entities


class DeckAcceptanceResourcesTests(unittest.TestCase):
    def test_vehicle_world_runs_all_five_groups_on_distinct_replicable_ships(self):
        adelaide = next((addon for addon in resources.ADDONS if addon.parent.name == 'Adelaide'), None)
        if adelaide is None:
            self.skipTest('The Adelaide add-on is absent from this checkout')
        config = resources.load_config('HMAS_Adelaide')
        scenario = config['deck_scenarios']['deck-helicopters']
        world = resources.resource_path(scenario['world'])
        entities = world_entities(world)
        named = [entity.name for entity in entities if entity.name and entity.kind != '$grp']
        self.assertEqual(len(named), len(set(named)))
        suite = next(entity for entity in entities if entity.name == scenario['entity'])
        chain = resources.prefab_chain(suite)
        settings, _ = resources.component_attributes(chain, SETTINGS, {})
        modes = resources.script_enum('CBM_DeckAcceptance')
        self.assertEqual(modes[int(settings['m_eCheck'])], 'HELICOPTERS')
        recorder, _ = resources.component_attributes(chain, RECORDER, {})
        self.assertEqual(recorder['m_iRequiredPlayers'], '2')
        names = re.findall(r'"([^"]+)"', ' '.join(suite.component(SETTINGS).child('m_aConcurrentScenarios').lines))
        self.assertEqual(len(names), 5)
        groups, ships = set(), set()
        shared = resources.read_file(TRIALS / 'Prefabs/Testing/CBM_DeckViewRecorder.et')[0]
        for name in names:
            group = next(entity for entity in entities if entity.name == name)
            chain = resources.prefab_chain(group)
            ids = resources.ancestry_block_ids(chain, (SETTINGS, RECORDER))
            self.assertEqual(ids[SETTINGS], shared.component(SETTINGS).id)
            settings, _ = resources.component_attributes(chain, SETTINGS, {})
            groups.add(modes[int(settings['m_eCheck'])])
            if modes[int(settings['m_eCheck'])] in ('HELICOPTER', 'CAR'):
                self.assertIn(settings['m_sCargoName'].strip('"'), named)
            prefab = settings['m_sShipPrefab'].strip('"')
            ships.add(prefab)
            self.assertEqual(sum(entity.ancestor == prefab for entity in entities), 1)
            ship = resources.read_file(resources.resource_path(prefab))[0]
            self.assertRegex(ship.id, r'^[0-9A-F]{16}$')
        self.assertEqual(groups, {'HELICOPTER', 'HELICOPTER_BOTS', 'LOADED', 'JEEP', 'CAR'})
        self.assertEqual(len(ships), 5)
        addons = json.loads(WORLD_ADDONS.read_text())
        self.assertIn('ADE1A1DE00000002', addons[world.stem])

    def test_adelaide_acceptance_scenarios_preserve_shared_settings_and_select_their_check(self):
        adelaide = next((addon for addon in resources.ADDONS if addon.parent.name == 'Adelaide'), None)
        if adelaide is None:
            self.skipTest('The Adelaide add-on is absent from this checkout')
        config = resources.load_config('HMAS_Adelaide')
        addons = json.loads(WORLD_ADDONS.read_text())
        shared = resources.read_file(TRIALS / 'Prefabs/Testing/CBM_DeckViewRecorder.et')[0]
        modes = {'deck-drive': 1, 'deck-lock': 2, 'deck-world': 3, 'deck-mp-car': 4,
                 'deck-mp-car-peers': 4, 'deck-bots': 8, 'deck-arrivals': 9}
        for key, mode in modes.items():
            with self.subTest(check=key):
                scenario = config['deck_scenarios'][key]
                world = resources.resource_path(scenario['world'])
                entities = world_entities(world)
                settings_entities = []
                for entity in entities:
                    if entity.name != scenario['entity']:
                        continue
                    chain = list(resources.prefab_chain(entity))
                    if any(root.component(SETTINGS) for root in chain):
                        settings_entities.append(chain)
                self.assertEqual(len(settings_entities), 1)
                chain = settings_entities[0]
                ids = resources.ancestry_block_ids(chain, (SETTINGS, RECORDER))
                self.assertEqual(ids[SETTINGS], shared.component(SETTINGS).id)
                settings, _ = resources.component_attributes(chain, SETTINGS, {})
                self.assertEqual(settings['m_eCheck'], str(mode))
                self.assertEqual(resources.numbers(settings['m_vMeasureMin']), [-15, 17.5, -100])
                self.assertEqual(resources.numbers(settings['m_vMeasureMax']), [15, 17.5, 100])
                recorder, _ = resources.component_attributes(chain, RECORDER, {})
                if mode in (1, 2, 9):
                    self.assertEqual(recorder['m_bRecord'], '0')
                else:
                    self.assertEqual(recorder['m_iExpectedBodies'], {8: '1', 4: '2'}.get(mode, '13'))
                if key.endswith('peers'):
                    self.assertEqual(recorder['m_iRequiredPlayers'], '2')
                self.assertIn('ADE1A1DE00000002', addons[world.stem])
                if mode == 3:
                    block = next(root.component(SETTINGS) for root in chain
                                 if root.component(SETTINGS) and root.component(SETTINGS).child('m_aBodies'))
                    names = re.findall(r'"([^"]+)"', ' '.join(block.child('m_aBodies').lines))
                    flown = re.findall(r'"([^"]+)"', ' '.join(block.child('m_aFlownBodies').lines))
                    self.assertEqual(len(names), 12)
                    self.assertEqual(len(names), len(set(names)))
                    self.assertTrue(set(flown) <= set(names))
                    authored = {entity.name for entity in entities}
                    authored.update(instance.kind for group in entities if group.kind == '$grp' for instance in group.children)
                    self.assertTrue(set(names) <= authored)

    def test_test_ocean_keeps_its_authored_bounds(self):
        # The game gives no player a body outside the world bounds, and Workbench refits them to
        # the open world's content when the shared ocean is saved.
        ocean = resources.read_file(resources.SUITE / 'addon/Worlds/Shared/CBM_TestOcean/CBM_TestOcean_Layers/default.layer')[0]
        self.assertEqual(resources.numbers(ocean.attributes['boundMins']), [-2048, -200, 4096])
        self.assertEqual(resources.numbers(ocean.attributes['boundMaxs']), [4096, 2048, 14336])


if __name__ == '__main__':
    unittest.main()
