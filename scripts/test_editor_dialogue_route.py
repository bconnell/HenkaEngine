"""Optional real graphical Editor Play route gate (Linux/offscreen SDL).
Usage: HENKA_VALIDATION_ID=<exact-candidate> python3 scripts/test_editor_dialogue_route.py <built-app> <new-output-dir> <synthetic-Bay-Supply-shop-dir>
No Python dependency for the engine or mandatory CTest. Never use a private
game project: this witness requires the exact reviewed synthetic route fixture
identified below, and copies it before launching the actual product.
"""
import os,pathlib,sys,subprocess,threading,time,json,re,hashlib,shutil
if not __debug__:
    raise RuntimeError("Run this assertion-based regression without Python -O")
if len(sys.argv)!=4:
    raise SystemExit(__doc__)
identity=os.environ['HENKA_VALIDATION_ID']
exe=pathlib.Path(sys.argv[1]).resolve(strict=True)
run=pathlib.Path(sys.argv[2]).resolve()
fixture=pathlib.Path(sys.argv[3]).resolve(strict=True)
sha=lambda p:hashlib.sha256(p.read_bytes()).hexdigest()
pins={
 'henka.project':'c627cc8d9209dae694834049888772b89bd799f67964376a93e273f90b269dba',
 'court.hscene':'7a8ef998d0d7205978a4f3c5573d387723fa718cf6a39c9baea5213737db22c9',
 'shop-checkout.hdlg':'61147a12e21e38aba221cc9b8005ff3753b6ac7ed1d4211bc8ea20ca3618d941',
 'checkout-state.lua':'150c6d7ede2c71a58dae7de84b4e8e9497075e62f156f941ad0e6d3613d906de',
 'sandbox3d.settings':'a0837ad830d1c8b5932950279e5fe12263996f55f8532c8751351ae185ce0f76'}
assert fixture.is_dir() and exe.is_file() and (exe.parent/'assets').is_dir()
assert all(not x.is_symlink() and x.is_file() for x in fixture.iterdir()),"Fixture must be flat ordinary owned file copies"
assert len(list(fixture.iterdir()))==106 and len(list(fixture.glob("*.hams")))==101
assert all(sha(fixture/name)==v for name,v in pins.items()),"Wrong synthetic route fixture"
assert run!=fixture and fixture not in run.parents,"Never write inside fixture"
original={p.name:sha(p) for p in fixture.iterdir()}
# The full fixture inventory is exactly the reviewed native entrance route
# witness: player97/camera start outside, counter18 with HDLG and Lua binding.
# Manifest/scene alone cannot establish the identity of source mesh geometry.
inventory=''.join(f'{name}\t{original[name]}\n' for name in sorted(original))
assert hashlib.sha256(inventory.encode()).hexdigest()=="8d66a04c99947321cad487ef35584ac3a98c72dc9b994897bdeb0528e465a7c5"
run.mkdir(exist_ok=False)
project=run/'project'
shutil.copytree(fixture,project)
assert {p.name:sha(p) for p in project.iterdir()}==original
class Session:
 def __init__(self,label):
  self.label=label; self.path=run/label; self.path.mkdir();self.lines=[];self.responses={};self.n=0;self.cv=threading.Condition();self.events=self.path/'events.txt';self.events.touch(); self.req=self.path/'capture-request.txt';self.capture=self.path/'capture';self.capture.mkdir();home=self.path/'home'
  for p in (home,home/'cache',home/'config',home/'data'):p.mkdir()
  env=dict(os.environ,HOME=str(home),XDG_CONFIG_HOME=str(home/'config'),XDG_DATA_HOME=str(home/'data'),XDG_CACHE_HOME=str(home/'cache'),MESA_SHADER_CACHE_DIR=str(home/'cache'),SDL_VIDEODRIVER='offscreen',SDL_AUDIODRIVER='dummy',LIBGL_ALWAYS_SOFTWARE='1',HENKA_AUTOMATION_INPUT_OWNED='1',HENKA_AUTOMATION_INPUT_FILE=str(self.events),HENKA_AUTOMATION_USER_DATA_BASE_PATH=str(project),HENKA_AUTOMATION_DIAGNOSTICS='1',HENKA_AUTOMATION_CAPTURE_OUTPUT_DIRECTORY=str(self.capture),HENKA_AUTOMATION_CAPTURE_REQUEST_FILE=str(self.req),HENKA_CANDIDATE_ID=identity)
  self.err=(self.path/'stderr.log').open('wb');self.p=subprocess.Popen([str(exe),'--mcp-stdio'],cwd=exe.parent,env=env,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=self.err)
  self.thread=threading.Thread(target=self.read,daemon=True);self.thread.start()
 def read(self):
  with (self.path/'stdout.log').open('wb') as f:
   for b in iter(self.p.stdout.readline,b''):
    f.write(b);f.flush();line=b.decode(errors='replace').strip()
    with self.cv:
     self.lines.append(line)
     if line.startswith('{'):
      try:o=json.loads(line);self.responses[o['id']]=o
      except (ValueError,KeyError):pass
     self.cv.notify_all()
 def rpc(self,name,args={}):
  self.n+=1;i=self.n;self.p.stdin.write((json.dumps({'jsonrpc':'2.0','id':i,'method':'tools/call','params':{'name':name,'arguments':args}})+'\n').encode());self.p.stdin.flush();deadline=time.monotonic()+45
  with self.cv:
   while i not in self.responses and self.p.poll() is None and time.monotonic()<deadline:self.cv.wait(0.5)
   assert i in self.responses,(name,self.p.poll(),self.lines[-10:]);o=self.responses[i];assert not o.get('error') and not o['result']['isError'],o;ret=o['result']['structuredContent'];assert ret['candidate_identity']==identity;return ret['state']
 def checkpoint(self):return (len(self.lines),len((self.path/"stderr.log").read_text(errors="replace").splitlines()))
 def find(self,pattern,sec=3,start=(0,0)):
  deadline=time.monotonic()+sec
  with self.cv:
   while time.monotonic()<deadline and self.p.poll() is None:
    for line in reversed(self.lines[start[0]:]+(self.path/"stderr.log").read_text(errors="replace").splitlines()[start[1]:]):
     m=re.search(pattern,line)
     if m:return m
    self.cv.wait(.25)
  return None
 def send(self,line):
  with self.events.open('a') as f:f.write(line+'\n');f.flush();os.fsync(f.fileno())
  time.sleep(.35)
 def key(self,k):self.send(f'key {k} down');self.send(f'key {k} up')
 def click(self,rect):
  x,y,w,h=rect;assert w>0 and h>0 and 0<=x+w/2<=1280 and 0<=y+h/2<=720,rect;x+=w/2;y+=h/2
  for s in (f'move {x} {y}',f'button left down {x} {y}',f'button left up {x} {y}'):self.send(s)
 def scroll(self,rect):
  x,y,w,h=rect;self.send(f'move {x+w/2} {y+h/2}');self.send('wheel 0 -1')
 def frame(self,name):
  tmp=self.req.with_suffix('.stage');tmp.write_text(name+'\n');tmp.rename(self.req);deadline=time.monotonic()+45
  while time.monotonic()<deadline and self.p.poll() is None:
   matches=list(self.capture.glob('*-'+name+'.bmp'))
   if matches and matches[0].stat().st_size>1000000:return str(matches[0].relative_to(run)),sha(matches[0])
   time.sleep(.25)
  raise RuntimeError('frame missing '+name)
 def close(self,success):
  if self.p.poll() is None:
   if success:
    self.rpc('henka.exit'); self.p.wait(timeout=20);assert self.p.returncode==0
   else:
    self.p.terminate()
    try:self.p.wait(timeout=5)
    except subprocess.TimeoutExpired:self.p.kill();self.p.wait(timeout=5)
  self.thread.join(timeout=5);self.err.close()
 def __enter__(self):return self
 def __exit__(self,t,v,tb):self.close(t is None)
rectpat=r'(-?\d+(?:\.\d+)?),(-?\d+(?:\.\d+)?),(-?\d+(?:\.\d+)?),(-?\d+(?:\.\d+)?)'
rect=lambda m:tuple(float(m.group(i)) for i in range(1,5))
obj=lambda o,n:next(x for x in o['objects'] if x['name']==n)
shape=lambda o:{x['name']:x['authoring']['topology'] for x in o['objects']}

result={}
with Session('controller-editor') as s:
 base=s.rpc('henka.observe');counter=obj(base,'Sales counter');did=counter['document_id'];eid=counter['runtime_entity']
 assert base['object_count']==100
 s.rpc('henka.select_object',{'document_id':did})
 p=s.find('Workspace UI geometry: .*details='+rectpat+r'\.',10);assert p;panel=rect(p)
 def find_scroll(pattern):
  m=s.find(pattern,1)
  for _ in range(60):
   if m:break
   s.scroll(panel);m=s.find(pattern,.7)
  assert m,pattern
  return m
 d=find_scroll(r'game_authoring_physics_disclosure available=1 entity_id='+str(eid)+r' expanded=([01]) rect='+rectpat+r'\.')
 if d.group(1)=='0':s.click(tuple(float(d.group(i)) for i in range(2,6)))
 ppat=r'game_authoring_play_controls available=1 entity_id='+str(eid)+r' play_state=(\d+) trigger_rect='+rectpat+r' play_rect='+rectpat
 m=find_scroll(ppat);assert m.group(1)=='0'
 play_rect=lambda m:tuple(float(m.group(i)) for i in range(6,10))
 ck=s.checkpoint();s.click(play_rect(m));assert s.rpc('henka.observe')['play_state']==1
 assert s.find(r'editor_controller_view active=1 actor=97\.',5,start=ck),'Configured editor Play never bound actor'
 first=s.rpc('henka.observe')['camera'];print('EDITOR START',first,flush=True)
 # Editor tools visible: gameplay keys are neutral.
 s.key('W');held=s.rpc('henka.observe')['camera'];assert abs(first['z']-held['z'])<.05,(first,held)
 s.key('F4')
 def pulse(key,hold=.12):
  with s.events.open('a') as f:f.write(f'key {key} down\n');f.flush();os.fsync(f.fileno())
  time.sleep(hold)
  with s.events.open('a') as f:f.write(f'key {key} up\n');f.flush();os.fsync(f.fileno())
  time.sleep(.25)
 def pose():return s.rpc('henka.observe')['camera']
 for i in range(35):
  c=pose()
  if -.95<=c['z']<=-.35:break
  pulse('W' if c['z']>-.35 else 'S')
 c=pose();assert -.95<=c['z']<=-.35 and abs(c['x'])<.15,c
 print('EDITOR AISLE',c,flush=True);s.frame('editor-aisle')
 for i in range(45):
  c=pose()
  if 1.0<=c['x']<=1.6:break
  pulse('D' if c['x']<1.0 else 'A',.04 if abs(c['x']-1.3)<1.0 else .1)
 c=pose();assert 1.0<=c['x']<=1.6,c
 import math
 yaw=math.atan2(-1.52-c['z'],1.68-c['x']);pitch=math.atan2(.58-c['y'],math.hypot(1.68-c['x'],-1.52-c['z']))
 dx=round(-(yaw-c['yaw'])/.0025);dy=round((c['pitch']-pitch)/.0025)
 s.send('move 640 360');s.send('button right down 640 360');s.send(f'move {640+dx} {360+dy}');s.send(f'button right up {640+dx} {360+dy}')
 ck=s.checkpoint();s.key('F');assert s.find(r'play_interact result=0 eligibility=3 document_id=18\.',6,start=ck)
 assert s.find(r'editor_controller_interact actor=97 camera=',6,start=ck)
 assert s.find(r'editor_dialogue event=1 target=18 graph=2026122701 revision=1 from=0 choice=0 to=10\.',10,start=ck),'F never opened native dialogue'
 before_modal=pose();s.frame('editor-dialogue-entry')
 modal_ck=s.checkpoint()
 s.key('W');s.key('F');s.key('F4');s.send('move 640 360');s.send('button right down 640 360');s.send('move 840 360');s.send('button right up 840 360')
 current=pose();assert all(abs(current[k]-before_modal[k])<.05 for k in ('x','z','yaw','pitch')),(before_modal,current)
 assert not s.find(r'play_interact result=',1,start=modal_ck),'Modal repeated F'
 s.key('DOWN');s.key('ENTER');assert s.find(r'editor_dialogue event=2 target=18 graph=2026122701 revision=2 from=10 choice=101 to=20\.',10,start=modal_ck)
 s.frame('editor-dialogue-choice')
 s.key('ESCAPE');assert s.p.poll() is None and s.rpc('henka.observe')['play_state']==1
 assert s.find(r'editor_dialogue event=4 target=18 graph=2026122701 revision=3 from=20 choice=0 to=0\.',10,start=modal_ck)
 s.frame('editor-dialogue-cancelled')
 ck=s.checkpoint();s.key('F');assert s.find(r'editor_dialogue event=1 target=18 graph=2026122701 revision=4 from=0 choice=0 to=10\.',10,start=ck)
 s.key('ESCAPE');assert s.find(r'editor_dialogue event=4 target=18 graph=2026122701 revision=5 from=10 choice=0 to=0\.',10,start=ck)
 print('EDITOR DIALOGUE CAPTURE, CHOICE, CANCEL AND REOPEN PASS',flush=True)
 s.key('F4')
 m=s.find(ppat.replace(r'play_state=(\d+)',r'play_state=(1)'),5)
 if not m:m=find_scroll(ppat.replace(r'play_state=(\d+)',r'play_state=(1)'))
 s.click(play_rect(m));assert s.rpc('henka.observe')['play_state']==2
 step=r'Game authoring step controls: name=Sales counter step_x=([-\d.]+) stop_x=([-\d.]+) y=([-\d.]+) width=([-\d.]+) height=(-?\d+(?:\.\d+)?)\.'
 m=s.find(step,5)
 if not m:m=find_scroll(step)
 _,stop,y,w,h=map(float,m.groups());ck=s.checkpoint();s.click((stop,y,w,h));restored=s.rpc('henka.observe')
 assert restored['play_state']==0 and not restored['play_scene_active'] and restored['object_count']==100
 assert s.find(r'editor_controller_view restored\.',5,start=ck)
 assert all(abs(restored['camera'][k]-base['camera'][k])<.001 for k in ('x','y','z','yaw','pitch','roll')),(restored['camera'],base['camera'])
 assert {p.name:sha(p) for p in project.iterdir() if p.is_file()}==original
 assert {p.name:sha(p) for p in fixture.iterdir()}==original
 result={'base':base['camera'],'first':first,'after_visible_W':held,'after_route':c,'restored':restored['camera'],'source_unchanged':True}
assert {p.name:sha(p) for p in fixture.iterdir()}==original
# The test intentionally opens the physics group and scrolls its panel.
# Normal editor shutdown saves these two preferences. No authored scene,
# manifest, runtime checkpoint, other setting, or source inventory may change.
after={p.name:sha(p) for p in project.iterdir() if p.is_file()}
assert after.keys()==original.keys()
assert all(after[name]==digest for name,digest in original.items() if name!='sandbox3d.settings')
before_lines=(fixture/'sandbox3d.settings').read_text().splitlines()
after_lines=(project/'sandbox3d.settings').read_text().splitlines()
assert len(before_lines)==len(after_lines)
preference_changes={}
for before,observed in zip(before_lines,after_lines):
 if before==observed:continue
 key,old=before.split('=',1);actual_key,new=observed.split('=',1)
 assert actual_key==key and key not in preference_changes
 if key=='ui.object_details.physics.expanded':
  assert old=='false' and new=='true'
 elif key=='ui.object_details.scroll.offset':
  import math
  assert float(old)==0.0 and math.isfinite(float(new)) and float(new)>=0.0
 else:
  raise AssertionError(f'Unexpected setting mutation: {key}')
 preference_changes[key]={'before':old,'after':new}
result['editor_preferences_only_after_shutdown']=preference_changes
result['candidate_identity']=identity
result['app_sha256']=sha(exe)
result['source_file_count']=len(original)
print('EDITOR-CONTROLLER-DIALOGUE-PLAY-PASS',flush=True)
(run/'editor-controller-receipt.json').write_text(json.dumps(result,indent=2))
