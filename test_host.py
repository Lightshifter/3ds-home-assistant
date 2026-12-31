#!/usr/bin/env python3
import json, subprocess, threading
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

root=Path(__file__).resolve().parent
def ent(id,state,name=None,**attrs):
    if name is not None: attrs["friendly_name"]=name
    return {"entity_id":id,"state":state,"attributes":attrs,"context":{"id":"abc","parent_id":None}}
states=[
 ent("light.kitchen","on","Kitchen",brightness=204),
 ent("light.living","on","Living Room",brightness=128),
 ent("light.bedroom","off","Bedroom"),
 ent("light.office","on",'Office "Desk"',brightness=255),
 ent("switch.fan","on","Bedroom Fan"),
 ent("switch.tv","off","TV Console"),
 ent("switch.garage","unavailable","Garage"),
 ent("scene.movie","unknown","Movie Night",entity_id=["light.living"]),
 ent("scene.morning","unknown","Good Morning"),
 ent("sensor.temperature","21.5","Temperature"),
]
calls=[]
errors=[]
class H(BaseHTTPRequestHandler):
 protocol_version="HTTP/1.1"
 def log_message(self,*args): pass
 def reply(self,status,data,mode="length"):
    b=json.dumps(data).encode() if not isinstance(data,bytes) else data
    self.send_response(status)
    self.send_header("Content-Type","application/json")
    self.send_header("Connection","close")
    if mode=="chunked":self.send_header("Transfer-Encoding","chunked")
    elif mode=="length":self.send_header("Content-Length",str(len(b)))
    elif mode=="truncated":self.send_header("Content-Length",str(len(b)+20))
    if status==302:self.send_header("Location","http://127.0.0.1:1/")
    self.end_headers()
    if mode=="chunked":
        for i in range(0,len(b),37):
            part=b[i:i+37]
            self.wfile.write(f"{len(part):X};test=yes\r\n".encode()+part+b"\r\n")
        self.wfile.write(b"0\r\nX-Test: done\r\n\r\n")
    else:self.wfile.write(b)
    self.close_connection=True
 def auth(self):
    if self.headers.get("Authorization")!="Bearer test-token-for-local-server":
        self.reply(401,{"message":"Unauthorized"});return False
    return True
 def do_GET(self):
    if not self.auth():return
    if self.path=="/api/states":self.reply(200,states,"chunked")
    elif self.path=="/test/close":self.reply(200,b"[]","close")
    elif self.path=="/test/truncated":self.reply(200,b"[]","truncated")
    elif self.path=="/test/redirect":self.reply(302,b"")
    else:self.reply(404,{})
 def do_POST(self):
    if not self.auth():return
    try:
        assert self.headers.get("Content-Type")=="application/json"
        body=json.loads(self.rfile.read(int(self.headers["Content-Length"])))
        id=body["entity_id"]
        e=next(x for x in states if x["entity_id"]==id)
        domain=id.split(".")[0]
        service="turn_on" if domain=="scene" else "toggle"
        assert self.path==f"/api/services/{domain}/{service}"
        if domain!="scene":e["state"]="off" if e["state"]=="on" else "on"
        calls.append((self.path,id))
        self.reply(200,[e])
    except Exception as ex:
        errors.append(str(ex));self.reply(500,{})

srv=ThreadingHTTPServer(("127.0.0.1",0),H)
threading.Thread(target=srv.serve_forever,daemon=True).start()
try:
    result=subprocess.run([str(root/"build/preview"),str(srv.server_port)],cwd=root,timeout=30)
finally:
    srv.shutdown()
assert result.returncode==0
assert not errors,errors
assert calls==[
 ("/api/services/light/toggle","light.kitchen"),
 ("/api/services/switch/toggle","switch.fan"),
 ("/api/services/scene/turn_on","scene.movie")],calls

from PIL import Image,ImageDraw
def compose(name):
    im=Image.new("RGB",(432,512),(5,9,15))
    im.paste(Image.open(root/f"build/{name}-top.ppm"),(16,10))
    im.paste(Image.open(root/f"build/{name}-bottom.ppm"),(56,262))
    return im
compose("main").save(root/"preview.png")
sheet=Image.new("RGB",(432*3,512))
for i,n in enumerate(["setup","main","error"]):sheet.paste(compose(n),(432*i,0))
sheet.save(root/"build/previews.png")
compose("setup").save(root/"preview-setup.png")
print("Mock Home Assistant integration tests passed.")
