# walker.py <UAL1_Standard.glb> <out>: the mannequin with three of its motions; run with python3 -I.
import json,struct,sys
b=open(sys.argv[1],'rb').read(); k=struct.unpack('<I',b[12:16])[0]; j=json.loads(b[20:20+k]); B=b[28+k:]
j['animations']=[a for a in j['animations'] if a['name'] in('Walk_Loop','Jog_Fwd_Loop','Idle_Loop')]
s=json.dumps(j,separators=(',',':')).encode(); s+=b' '*(-len(s)%4)
open(sys.argv[2],'wb').write(b'glTF'+struct.pack('<IIII',2,28+len(s)+len(B),len(s),0x4E4F534A)+s+struct.pack('<II',len(B),0x004E4942)+B)
print(len(j['animations']),[ (n.get('name'),n.get('mesh')) for n in j['nodes'] if 'mesh' in n])
