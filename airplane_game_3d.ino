// Tilt-controlled 3D city flight game: ESP32 + MPU6050
// Join Wi-Fi "PlaneGame" (password 12345678), then open http://192.168.4.1
#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>

const int SDA_PIN = 21, SCL_PIN = 22;
const uint8_t MPU = 0x68;          // AD0 to GND or unconnected
WebServer server(80);
float zeroRoll = 0, zeroPitch = 0, roll = 0, pitch = 0;
bool sensorOk = false;

const char PAGE[] PROGMEM = R"HTML(
<!doctype html><html><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<title>City Flight 3D</title>
<style>body{margin:0;overflow:hidden;background:#000;touch-action:none;font:bold 18px sans-serif;color:#fff;text-shadow:0 1px 3px #000}
canvas{display:block;width:100vw;height:100vh}#h{position:fixed;left:12px;top:10px;white-space:pre}
#m{position:fixed;left:0;right:0;top:28%;text-align:center;pointer-events:none}</style>
</head><body><canvas id="c"></canvas><div id="h"></div><div id="m"></div><script>
const cv=document.getElementById('c'),gl=cv.getContext('webgl'),$=i=>document.getElementById(i);
if(!gl){$('m').textContent='This browser does not support WebGL.';throw 0}

// ---------- shaders: sunlight, windows, roads, haze ----------
const VS=`attribute vec3 p,n;uniform mat4 vp,m;varying vec3 w,N;
void main(){vec4 q=m*vec4(p,1.);w=q.xyz;N=mat3(m)*n;gl_Position=vp*q;}`;
const FS=`precision mediump float;varying vec3 w,N;uniform vec3 col,eye;uniform int mode;
float hash(vec2 v){return fract(sin(dot(v,vec2(12.9898,78.233)))*43758.5453);}
void main(){
 vec3 n=normalize(N),c=col,sun=normalize(vec3(.5,.8,.3));
 if(mode==1&&abs(n.y)<.5){                       // building walls
  vec2 u=vec2(abs(n.x)>.5?w.z:w.x,w.y)/vec2(3.,3.5);
  vec2 f=fract(u);
  if(f.x>.2&&f.x<.8&&f.y>.25&&f.y<.8){
   float r=hash(floor(u));
   c=r>.85?vec3(1.,.85,.5):mix(vec3(.12,.2,.3),vec3(.45,.65,.8),r*.6);
  }
 }
 if(mode==2){                                    // ground: streets and parks
  vec2 g=mod(w.xz,60.);
  float dx=min(g.x,60.-g.x),dz=min(g.y,60.-g.y);
  c=vec3(.33,.36,.3)+.03*hash(floor(w.xz/4.));
  if(dx<8.||dz<8.){
   c=vec3(.17,.17,.19);
   if((dx<.35&&dz>8.&&mod(w.z,8.)<4.)||(dz<.35&&dx>8.&&mod(w.x,8.)<4.))c=vec3(.9,.8,.35);
  }
 }
 vec3 lit=c*(.45+.65*max(dot(n,sun),0.));
 float fog=smoothstep(150.,460.,distance(w,eye));
 gl_FragColor=vec4(mix(lit,vec3(.68,.8,.9),fog),1.);
}`;
function sh(t,s){const o=gl.createShader(t);gl.shaderSource(o,s);gl.compileShader(o);
 if(!gl.getShaderParameter(o,gl.COMPILE_STATUS))throw gl.getShaderInfoLog(o);return o}
const pr=gl.createProgram();gl.attachShader(pr,sh(gl.VERTEX_SHADER,VS));gl.attachShader(pr,sh(gl.FRAGMENT_SHADER,FS));
gl.linkProgram(pr);gl.useProgram(pr);
const aP=gl.getAttribLocation(pr,'p'),aN=gl.getAttribLocation(pr,'n'),U={};
for(const k of['vp','m','col','eye','mode'])U[k]=gl.getUniformLocation(pr,k);
gl.enableVertexAttribArray(aP);gl.enableVertexAttribArray(aN);gl.enable(gl.DEPTH_TEST);

// ---------- meshes ----------
function mesh(d){const b=gl.createBuffer();gl.bindBuffer(gl.ARRAY_BUFFER,b);
 gl.bufferData(gl.ARRAY_BUFFER,new Float32Array(d),gl.STATIC_DRAW);return{b,n:d.length/6}}
const cubeData=[];
for(let a=0;a<3;a++)for(const s of[-1,1])
 for(const[u,v]of[[-1,-1],[1,-1],[1,1],[-1,-1],[1,1],[-1,1]]){
  const p=[0,0,0],n=[0,0,0];p[a]=s/2;p[(a+1)%3]=u/2;p[(a+2)%3]=v/2;n[a]=s;cubeData.push(...p,...n)}
const CUBE=mesh(cubeData);
// smooth fuselage: [z, radius] rings from nose to tail
const rings=[[-4,0],[-3.7,.35],[-3,.6],[-2,.72],[1,.72],[2.5,.45],[3.8,.12]],body=[];
for(let i=0;i<rings.length-1;i++)for(let k=0;k<16;k++){
 const v=(r,j)=>{const a=j*Math.PI/8,[z,R]=rings[r];return[Math.cos(a)*R,Math.sin(a)*R,z,Math.cos(a),Math.sin(a),0]};
 body.push(...v(i,k),...v(i+1,k),...v(i+1,k+1),...v(i,k),...v(i+1,k+1),...v(i,k+1))}
const BODY=mesh(body);

// ---------- matrix maths (column-major) ----------
const mul=(a,b)=>{const o=new Array(16);for(let c=0;c<4;c++)for(let r=0;r<4;r++)
 o[c*4+r]=a[r]*b[c*4]+a[4+r]*b[c*4+1]+a[8+r]*b[c*4+2]+a[12+r]*b[c*4+3];return o};
const T=(x,y,z)=>[1,0,0,0,0,1,0,0,0,0,1,0,x,y,z,1];
const S=(x,y,z)=>[x,0,0,0,0,y,0,0,0,0,z,0,0,0,0,1];
const RX=a=>{const c=Math.cos(a),s=Math.sin(a);return[1,0,0,0,0,c,s,0,0,-s,c,0,0,0,0,1]};
const RY=a=>{const c=Math.cos(a),s=Math.sin(a);return[c,0,-s,0,0,1,0,0,s,0,c,0,0,0,0,1]};
const RZ=a=>{const c=Math.cos(a),s=Math.sin(a);return[c,s,0,0,-s,c,0,0,0,0,1,0,0,0,0,1]};
function view(e,t){
 const nz=norm([e[0]-t[0],e[1]-t[1],e[2]-t[2]]),nx=norm([nz[2],0,-nz[0]]),
 ny=[nz[1]*nx[2]-nz[2]*nx[1],nz[2]*nx[0]-nz[0]*nx[2],nz[0]*nx[1]-nz[1]*nx[0]],d=a=>-(a[0]*e[0]+a[1]*e[1]+a[2]*e[2]);
 return[nx[0],ny[0],nz[0],0,nx[1],ny[1],nz[1],0,nx[2],ny[2],nz[2],0,d(nx),d(ny),d(nz),1]}
function norm(v){const l=Math.hypot(...v)||1;return v.map(x=>x/l)}
function persp(asp){const f=1/Math.tan(.55),n=1,F=700;
 return[f/asp,0,0,0,0,f,0,0,0,0,(F+n)/(n-F),-1,0,0,2*F*n/(n-F),0]}
function draw(ms,m,col,mode=0){
 gl.bindBuffer(gl.ARRAY_BUFFER,ms.b);
 gl.vertexAttribPointer(aP,3,gl.FLOAT,false,24,0);gl.vertexAttribPointer(aN,3,gl.FLOAT,false,24,12);
 gl.uniformMatrix4fv(U.m,false,m);gl.uniform3fv(U.col,col);gl.uniform1i(U.mode,mode);
 gl.drawArrays(gl.TRIANGLES,0,ms.n)}
const box=(x,y,z,w,h,d,col,mode)=>draw(CUBE,mul(T(x,y,z),S(w,h,d)),col,mode);

// ---------- endless city: the same block always has the same building ----------
const CELL=60;
const rnd=(i,j,k)=>{const v=Math.sin(i*127.1+j*311.7+k*74.7)*43758.5453;return v-Math.floor(v)};
function building(i,j){
 if(i===0&&Math.abs(j)<5)return null;            // clear corridor at the start
 if(rnd(i,j,1)<.18)return null;                  // park
 const w=18+rnd(i,j,2)*18,d=18+rnd(i,j,3)*18,h=12+Math.pow(rnd(i,j,4),2.5)*85;
 const cols=[[.62,.6,.56],[.5,.55,.62],[.66,.45,.35],[.75,.73,.68],[.35,.45,.55]];
 return{x:i*CELL+30,z:j*CELL+30,w,d,h,col:cols[rnd(i,j,5)*5|0]}}

// ---------- game ----------
let tilt={r:0,p:0,ok:false},link=false;
async function poll(){ 
 try{tilt=await(await fetch('/data',{cache:'no-store'})).json();link=true}catch(e){link=false}
 setTimeout(poll,40)}
poll();
let P,ring,score,best=0,rings_=0,over,last=0,cam;
const fwd=()=>[Math.sin(P.h)*Math.cos(P.pit),Math.sin(P.pit),-Math.cos(P.h)*Math.cos(P.pit)];
function newRing(){                              // placed above a nearby street
 const f=fwd(),x=P.x+f[0]*180+(Math.random()-.5)*120,z=P.z+f[2]*180+(Math.random()-.5)*120;
 ring={x:Math.round(x/CELL)*CELL,y:20+Math.random()*40,z:Math.round(z/CELL)*CELL}}
function reset(){P={x:30,y:35,z:0,h:0,pit:0,bank:0,v:35};score=0;rings_=0;over=false;cam=null;newRing()}
reset();
cv.onclick=()=>{if(over)reset()};
const clamp=(v,a,b)=>Math.max(a,Math.min(b,v));
const axis=a=>Math.abs(a)<4?0:clamp((a-Math.sign(a)*4)/26,-1,1);

function crashed(){
 if(P.y<1.5)return true;
 const ci=Math.floor(P.x/CELL),cj=Math.floor(P.z/CELL);
 for(let i=ci-1;i<=ci+1;i++)for(let j=cj-1;j<=cj+1;j++){
  const b=building(i,j);
  if(b&&Math.abs(P.x-b.x)<b.w/2+2&&Math.abs(P.z-b.z)<b.d/2+2&&P.y<b.h+1)return true}
 return false}

function update(dt){
 if(over||!link||!tilt.ok)return;
 const k=Math.min(1,dt*3);                       // gives the plane some weight
 P.bank+=(axis(tilt.r)*.9-P.bank)*k;
 P.pit+=(-axis(tilt.p)*.5-P.pit)*k;
 if(P.y>140&&P.pit>0)P.pit=0;                    // ceiling
 P.h+=Math.tan(P.bank)*.75*dt;                   // banking turns the plane
 P.v=clamp(P.v+(-Math.sin(P.pit)*18+(38-P.v)*.4)*dt,25,60); // dive = faster
 const f=fwd();P.x+=f[0]*P.v*dt;P.y+=f[1]*P.v*dt;P.z+=f[2]*P.v*dt;
 score+=dt*5;
 const dx=ring.x-P.x,dy=ring.y-P.y,dz=ring.z-P.z;
 if(Math.hypot(dx,dy,dz)<10){score+=100;rings_++;newRing()}
 else if(Math.hypot(dx,dz)>320||(dx*f[0]+dz*f[2]<-80))newRing();
 if(crashed()){over=true;best=Math.max(best,score|0)}}

function render(t){
 const dpr=Math.min(devicePixelRatio||1,1.5),W=innerWidth*dpr|0,H=innerHeight*dpr|0;
 if(cv.width!==W||cv.height!==H){cv.width=W;cv.height=H}
 gl.viewport(0,0,W,H);gl.clearColor(.68,.8,.9,1);gl.clear(gl.COLOR_BUFFER_BIT|gl.DEPTH_BUFFER_BIT);
 const f=fwd(),want=[P.x-f[0]*17,Math.max(3,P.y-f[1]*17+5),P.z-f[2]*17];
 cam=want;
 gl.uniformMatrix4fv(U.vp,false,mul(persp(W/H),view(cam,[P.x+f[0]*8,P.y+f[1]*8+1,P.z+f[2]*8])));
 gl.uniform3fv(U.eye,cam);
 box(P.x,-1,P.z,1000,2,1000,[.3,.3,.3],2);
 const ci=Math.floor(P.x/CELL),cj=Math.floor(P.z/CELL);
 for(let i=ci-8;i<=ci+8;i++)for(let j=cj-8;j<=cj+8;j++){
  const b=building(i,j);if(!b)continue;
  if((b.x-P.x)*Math.sin(P.h)-(b.z-P.z)*Math.cos(P.h)<-90)continue; // behind us
  box(b.x,b.h/2,b.z,b.w,b.h,b.d,b.col,1);
  box(b.x,b.h+1,b.z,b.w*.4,2,b.d*.4,[.3,.3,.32]);
  if(b.h>60)box(b.x,b.h+7,b.z,.5,10,.5,[.8,.2,.2])}
 for(let k=0;k<20;k++){                          // gold target ring
  const a=k*Math.PI/10;
  draw(CUBE,mul(T(ring.x,ring.y,ring.z),mul(RY(-P.h),mul(RZ(a),mul(T(0,8,0),S(2.7,1,1))))),[1.4,1,.1])}
 // airplane
 const M=mul(T(P.x,P.y,P.z),mul(RY(-P.h),mul(RX(P.pit),RZ(-P.bank))));
 const part=(x,y,z,w,h,d,c,yaw=0)=>draw(CUBE,mul(M,mul(T(x,y,z),mul(RY(yaw),S(w,h,d)))),c);
 const white=[.92,.93,.95],red=[.8,.1,.1],dark=[.15,.18,.22];
 draw(BODY,M,white);
 for(const s of[-1,1]){
  part(s*2.8,-.15,.3,5,.14,1.4,white,-s*.28);    // swept wing
  part(s*5.1,.25,.98,.14,.8,.8,red);             // winglet
  part(s*1.3,.15,3.1,2.2,.1,.8,white,-s*.3);     // tailplane
  part(s*2.2,-.6,-.1,.65,.65,1.6,[.55,.58,.62]); // engine
  part(s*2.2,-.6,-.92,.45,.45,.1,dark)}
 part(0,1.15,3.1,.14,1.9,1.1,red);               // fin
 part(0,.55,-2.7,.7,.3,.7,dark);                 // cockpit
}

function hud(){
 const dx=ring.x-P.x,dz=ring.z-P.z;
 let a=Math.atan2(dx,-dz)-P.h;a=Math.atan2(Math.sin(a),Math.cos(a));
 const way=Math.abs(a)<.25?'ahead':a>0?'right ►':'◄ left';
 $('h').textContent=`Score ${score|0}   Best ${best}\nSpeed ${P.v*3.6|0} km/h\nAltitude ${P.y|0} m\nRings ${rings_}\nRing: ${Math.hypot(dx,dz)|0} m ${way}, ${ring.y>P.y+5?'higher':ring.y<P.y-5?'lower':'level'}`;
 $('m').textContent=!link?'Connecting to ESP32...':!tilt.ok?'MPU6050 not found. Check wiring.':over?'CRASHED! Tap to fly again':''}

function loop(t){
 const dt=clamp((t-last)/1000,0,.05);last=t;
 update(dt);render(t);hud();requestAnimationFrame(loop)}
requestAnimationFrame(loop);
</script></body></html>
)HTML";

bool writeReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(MPU);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

// Reads the accelerometer and converts gravity direction into tilt angles
bool readAngles(float &r, float &p) {
  Wire.beginTransmission(MPU);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(MPU, (uint8_t)6) != 6) return false;
  int16_t v[3];
  for (int i = 0; i < 3; i++) {
    uint8_t hi = Wire.read();
    uint8_t lo = Wire.read();
    v[i] = (int16_t)((hi << 8) | lo);
  }
  float ax = v[0], ay = v[1], az = v[2];
  r = atan2(ay, az) * 180.0 / PI;
  p = atan2(-ax, sqrt(ay * ay + az * az)) * 180.0 / PI;
  return true;
}

void startSensor() {
  sensorOk = writeReg(0x6B, 0x00);   // wake up
  if (!sensorOk) return;
  writeReg(0x1A, 0x03);              // low-pass filter
  delay(100);
  float r, p, sr = 0, sp = 0;
  int n = 0;
  for (int i = 0; i < 100; i++) {    // calibrate: keep still
    if (readAngles(r, p)) { sr += r; sp += p; n++; }
    delay(5);
  }
  if (n) { zeroRoll = sr / n; zeroPitch = sp / n; }
}

void setup() {
  Serial.begin(115200);
  Wire.begin(SDA_PIN, SCL_PIN);
  delay(500);
  startSensor();
  Serial.println(sensorOk ? "MPU6050 OK" : "MPU6050 not found");

  WiFi.softAP("PlaneGame", "12345678");
  Serial.print("Open http://");
  Serial.println(WiFi.softAPIP());

  server.on("/", []() { server.send_P(200, "text/html", PAGE); });
  server.on("/data", []() {
    char out[64];
    snprintf(out, sizeof(out), "{\"r\":%.1f,\"p\":%.1f,\"ok\":%s}",
             roll, pitch, sensorOk ? "true" : "false");
    server.send(200, "application/json", out);
  });
  server.begin();
}

void loop() {
  server.handleClient();
  static unsigned long t = 0;
  if (millis() - t >= 20) {
    t = millis();
    float r, p;
    sensorOk = sensorOk && readAngles(r, p);
    if (sensorOk) {
      roll  = 0.7 * roll  + 0.3 * (r - zeroRoll);   // smoothing
      pitch = 0.7 * pitch + 0.3 * (p - zeroPitch);
    }
  }
}
