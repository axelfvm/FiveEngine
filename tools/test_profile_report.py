import tempfile
import unittest
from pathlib import Path
import profile_report as p

class ProfileReport(unittest.TestCase):
    def test_union_across_cores_and_stages(self):
        a=p.union([(100,160),(110,180)])
        b=p.union([(140,200)])
        r=p.metrics_razor(([(100,220)],{'TA':a,'3D':b},p.union(a+b)),110,210)
        self.assertEqual((r['busy_us'],r['busy_pct'],r['ta_d3_overlap_us']),(90,90,40))
    def test_missing_vs_measured_idle(self):
        self.assertIsNone(p.metrics_razor(([(10,15),(16,20)],{},[]),10,20))
        self.assertEqual(p.metrics_razor(([(10,20)],{'TA':[],'3D':[]},[]),10,20)['busy_pct'],0)
        self.assertIsNone(p.metrics_razor(([(10,20)],{},[]),9,20))
    def test_agent_coverage(self):
        def sample(pct):
            return {'cpu':{'scope':'system','error_code':0,'percent':dict(zip(('CPU0','CPU1','CPU2','CPU3'),pct))},
                    'fps':{'source':'framebuffer_submissions','error_code':0,'value':20}}
        rows=[(1,11,sample((20,50,80,None))),(11,21,sample((60,50,20,None)))]
        valid=p.metrics_agent(rows,6,16)
        self.assertEqual(valid['cpu_busy_pct'],[40,50,50,None])
        self.assertEqual(valid['framebuffer_submissions_per_second'],20)
        self.assertEqual(p.metrics_agent(rows,6,25)['cpu_busy_pct'],[None]*4)
    def test_decoder_integration_checks_pid_loss_and_clock_window(self):
        with tempfile.TemporaryDirectory() as f:
            decoder=Path(f)/'rzlv.py'
            decoder.write_text(
                "def read_live(p):\n"
                " return {'metadata':{'pid':'0x32'},'pa_config':{'group':1},'clocks':["
                "{'kernel_before_us':1000,'kernel_after_us':1000},{'kernel_before_us':1200,'kernel_after_us':1200}],"
                "'batches':[{'start_us':0,'end_us':50,'entry_count':0},{'start_us':50,'end_us':250,'entry_count':4}],"
                "'pa_jobs':[{'stage':'TA','start_us':90,'end_us':150},{'stage':'3D','start_us':140,'end_us':200}]}\n"
                "def summarize(capture,pid):return {'trace_complete':pid==50}\n"
                "def clock_mapper(capture):return lambda x:x+950\n")
            gpu=p.load_razor(decoder,Path(f)/'capture.rzlv',50)
            self.assertEqual(p.metrics_razor(gpu,1000,1200)['busy_us'],110)
            self.assertIsNone(p.metrics_razor(gpu,999,1200))
            with self.assertRaisesRegex(ValueError,'PID'):
                p.load_razor(decoder,Path(f)/'capture.rzlv',51)


    def test_agent_watch_drop_marker_does_not_invent_busy(self):
        with tempfile.TemporaryDirectory() as f:
            path=Path(f)/'agent.jsonl'
            lines=['{"watch_id":"1","dropped_samples":3}',
                   '{"watch_id":"1","foreground":{"pid":5,"error_code":0},"begin_us":"20","end_us":"30"}']
            path.write_text(chr(10).join(lines)+chr(10))
            rows=p.agent_windows(path,5)
            self.assertEqual(len(rows),1)
            self.assertEqual(p.metrics_agent(rows,10,30)['cpu_busy_pct'],[None]*4)

    def test_duplicate_debug_snapshot(self):
        with tempfile.TemporaryDirectory() as f:
            path=Path(f)/'profile.jsonl'
            row='{"schema":1,"session_us":1,"window":1,"pid":1,"begin_us":1,"end_us":2}'
            path.write_text(row+'\n{"profile":'+row+'}\n')
            self.assertEqual(len(p.engine_windows(path)),1)

if __name__=='__main__':
    unittest.main()
