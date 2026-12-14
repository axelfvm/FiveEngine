"""Host regressions for authored projects; fixtures stay inside build and are removed."""
import json,sys,shutil,struct,tempfile,unittest,zlib
from pathlib import Path
ROOT=Path(__file__).resolve().parents[1];sys.path.insert(0,str(ROOT/'tools'))
from cook_project import cook,ident
class CookerTests(unittest.TestCase):
    def setUp(self):
        (ROOT/'build').mkdir(exist_ok=True)
        self.temp=tempfile.TemporaryDirectory(prefix='cook-test-',dir=ROOT/'build');self.base=Path(self.temp.name)
        for p in (ROOT/'examples/file_game').iterdir():
            if p.is_file() and p.name!='main.c':shutil.copyfile(p,self.base/p.name)
        self.project=self.base/'project.json';self.out=self.base/'cooked'
    def tearDown(self):self.temp.cleanup()
    def edit(self,file,change):
        p=self.base/file;data=json.loads(p.read_text());change(data);p.write_text(json.dumps(data));return data
    def run_cook(self):return cook(self.project,self.out)[0]
    def test_deterministic_incremental_and_dependency_report(self):
        first=self.run_cook();times={n:(self.out/n).stat().st_mtime_ns for n in first['files']};second=self.run_cook()
        self.assertEqual(first,second);self.assertEqual(times,{n:(self.out/n).stat().st_mtime_ns for n in first['files']})
        for n in first['files']:
            data=(self.out/n).read_bytes()
            if n.endswith('.f5s'):self.assertEqual(struct.unpack_from('<I',data,12)[0],4)
        self.assertEqual(first['scenes']['gallery']['id'],ident('scene:gallery'))
        self.assertEqual(len(first['scenes']['gallery']['assets']),4)
    def test_revision_updates_path_but_preserves_logical_id_and_unrelated_output(self):
        first=self.run_cook();(self.out/'keep.txt').write_text('evidence')
        p=self.base/'floor.obj';p.write_text(p.read_text().replace('v -3 -1 -2','v -4 -1 -2'))
        second=self.run_cook();a,b=first['assets']['floor'],second['assets']['floor']
        self.assertEqual(a['id'],b['id']);self.assertNotEqual(a['path'],b['path']);self.assertFalse((self.out/a['path']).exists());self.assertTrue((self.out/'keep.txt').exists())
    def test_duplicate_payload_aliases_share_asset(self):
        self.edit('project.json',lambda p:p['assets'].update({'duplicate':dict(p['assets']['floor'])}))
        report=self.run_cook();self.assertNotEqual(report['assets']['floor']['id'],report['assets']['duplicate']['id']);self.assertEqual(report['assets']['floor']['id'],ident('asset:floor'));self.assertEqual(report['assets']['floor']['path'],report['assets']['duplicate']['path'])
        data=(self.out/'project.f5p').read_bytes();self.assertEqual(struct.unpack_from('<I',data,12)[0],5)
    def test_multi_material_obj_expands_primitives_and_dependencies(self):
        p=self.base/'cube.obj';body=p.read_text().replace('f 1 4 3 2','usemtl A\nf 1 4 3 2\nusemtl B');p.write_text(body)
        self.edit('project.json',lambda v:v['assets']['cube'].update(materials={'A':'warm','B':'cool'}))
        self.edit('cube.prefab.json',lambda v:v.pop('material'))
        report=self.run_cook();self.assertEqual(len(report['mesh_groups']['cube']),2);self.assertEqual(report['scenes']['gallery']['nodes'],8)
    def test_static_batch_merges_static_nodes_per_sector_on_pc(self):
        def scene(s):
            s['static_batch']={'sector':128}
            s['nodes'][0]['static']=True
            for i,x in enumerate((10,20,30)):s['nodes'].append({'id':'crate%d'%i,'mesh':'cube','material':'warm','position':[x,0,5],'scale':[2,2,2],'static':True})
            s['nodes'][1]['children'][0]['static']=True  # under a behavior: must stay dynamic
        self.edit('gallery.scene.json',scene)
        report=self.run_cook();info=report['scenes']['gallery']['static_batch']
        self.assertEqual(info,dict(sector=128.0,groups=2,merged_nodes=4,baked_nodes=2))
        self.assertEqual(report['scenes']['gallery']['nodes'],7+2)
        baked=sorted(k for k in report['assets'] if k.startswith('baked:gallery:'))
        self.assertEqual(len(baked),2)
        cube=(self.out/report['assets']['cube']['path']).read_bytes();cv=struct.unpack_from('<I',cube,8)[0]
        crates=(self.out/report['assets'][[k for k in baked if '_warm_' in k][0]]['path']).read_bytes()
        nv,ni=struct.unpack_from('<II',crates,8);self.assertEqual(nv,3*cv)
        first=struct.unpack_from('<8f',cube,16);merged=struct.unpack_from('<8f',crates,16)
        # Scale 2, translation (10,0,5); sector (0,0) origin.
        for k in range(3):self.assertAlmostEqual(merged[k],first[k]*2+(10,0,5)[k],places=4)
        self.assertAlmostEqual(sum(c*c for c in merged[3:6]),1.0,places=4)
        # The cube mesh still serves the dynamic node; the floor mesh is no longer resident.
        ids=report['scenes']['gallery']['assets']
        self.assertIn(report['assets']['cube']['id'],ids);self.assertNotIn(report['assets']['floor']['id'],ids)
    def test_missing_reference_preserves_previous_build(self):
        first=self.run_cook();manifest=(self.out/'project.f5p').read_bytes()
        self.edit('gallery.scene.json',lambda p:p['nodes'][0].update(mesh='missing'))
        with self.assertRaises(ValueError):self.run_cook()
        self.assertEqual(manifest,(self.out/'project.f5p').read_bytes())
    def test_prefab_cycle_rejected(self):
        self.edit('cube.prefab.json',lambda p:p.update(prefab='cube'))
        with self.assertRaises(ValueError):self.run_cook()
    def test_prefab_behavior_bindings_are_preserved_and_extended(self):
        self.edit('gallery.scene.json',lambda p:p['nodes'][1]['children'][0].update(behaviors=[{'type':'rotate','params':[0,1,0],'enabled':False}]))
        report=self.run_cook();self.assertEqual(report['scenes']['gallery']['behaviors'],6)
        data=(self.out/report['scenes']['gallery']['path']).read_bytes();self.assertEqual(struct.unpack_from('<I',data,4)[0],2);self.assertEqual(struct.unpack_from('<I',data,40)[0],6)
    def test_invalid_behavior_parameters_and_timer_rejected(self):
        self.edit('gallery.scene.json',lambda p:p['nodes'][1].update(behaviors=[{'type':'rotate','params':[1,2]}]))
        with self.assertRaises(ValueError):self.run_cook()
        self.edit('gallery.scene.json',lambda p:p['nodes'][1].update(behaviors=[{'type':'timer_emit','params':[0,0],'events':['beat']}]))
        with self.assertRaises(ValueError):self.run_cook()
    def test_custom_behavior_names_are_cooked_without_executable_code(self):
        self.edit('gallery.scene.json',lambda p:p['nodes'][1].update(behaviors=[{'type':'application_custom','params':[1],'events':['hit']}]))
        report=self.run_cook();self.assertEqual(report['scenes']['gallery']['behaviors'],3)
    def test_duplicate_node_rejected(self):
        self.edit('gallery.scene.json',lambda p:p['nodes'].append(dict(p['nodes'][0])))
        with self.assertRaises(ValueError):self.run_cook()
    def test_nonfinite_transform_rejected(self):
        self.edit('gallery.scene.json',lambda p:p['nodes'][0].update(position=[float('nan'),0,0]))
        with self.assertRaises(ValueError):self.run_cook()
    def test_typo_and_nonboolean_flags_rejected(self):
        self.edit('gallery.scene.json',lambda p:p['nodes'][0].update(no_shadow='false'))
        with self.assertRaises(ValueError):self.run_cook()
        self.edit('gallery.scene.json',lambda p:p['nodes'][0].update(no_shadow=False,unexpected=True))
        with self.assertRaises(ValueError):self.run_cook()
    def test_budget_rejected(self):
        self.edit('project.json',lambda p:p['budgets'].update(mesh_bytes=4096))
        with self.assertRaises(ValueError):self.run_cook()
    def test_path_escape_and_duplicate_json_keys_rejected(self):
        self.edit('project.json',lambda p:p['assets']['floor'].update(source='../external.obj'))
        with self.assertRaises(ValueError):self.run_cook()
        self.project.write_text('{"version":1,"version":1}')
        with self.assertRaises(ValueError):self.run_cook()
if __name__=='__main__':unittest.main()
