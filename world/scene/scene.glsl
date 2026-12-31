// Passes share a local east/north/up frame. Photographic sky is at infinity.
uniform vec3 eye, centre;
uniform mat3 camera, body;
uniform vec2 lens;
uniform float nearPlane;
uniform sampler2D clouds, photo, shade;
uniform sampler2DShadow occluders;
uniform float original;
uniform vec3 paintColor;
const float pi=3.14159265;
const float bearing=4.83;
const vec3 sun=vec3(-.978,.116,.174);
const vec3 radiance=vec3(1.,.61,.28);
vec2 shadowXY(vec3 p) {return (p.xy-p.z*sun.xy/sun.z)/8192.+.5;}
// Project local airframe geometry onto a small light-facing plane in metres.
vec3 sunView(vec3 p) {
    vec3 u=normalize(cross(sun,vec3(0,0,1)));
    return vec3(dot(p,u),dot(p,cross(u,sun)),-dot(p,sun))/6.0;
}

#ifdef VERTEX
layout(location=0) in vec3 position;
layout(location=1) in float kind;
layout(location=2) in float hinge;
uniform vec3 applied;
uniform vec2 ailerons;
vec2 rotateAbout(vec2 p,vec2 origin,float a){
    float c=cos(a),s=sin(a);
    return origin+mat2(c,s,-s,c)*(p-origin);
}
// Observer-side animation. Ranges in radians from J3Cub's Conventional
// Controls.xml with the bench's positive nose-up, roll-right, yaw-right axes.
vec3 pose(vec3 p){
    if(hinge==1.)p.yz=rotateAbout(p.yz,vec2(-.381,.835+.027*abs(p.x)),-.31*applied.y*sign(p.x));
    if(hinge==2.)p.yz=rotateAbout(p.yz,vec2(-4.22,.16),-.14*applied.x);
    if(hinge==3.)p.xy=rotateAbout(p.xy,vec2(0.,-4.35),.52*applied.z);
    if(hinge==4.) {
        float c=mix(.34,.20,abs(p.x)/1.2);
        float control=p.x<0.?-ailerons.x:ailerons.y;
        p.yz=rotateAbout(p.yz,vec2(-.008927-.47*c,.09365+.05241*abs(p.x)-.01645*c),-.314159*control);
    }
    if(hinge==5.)p.yz=rotateAbout(p.yz,vec2(-.818927-.47*mix(.22,.14,abs(p.x)/.4),.037),-.349066*applied.x);
    if(hinge==6.)p.xy=rotateAbout(p.xy,vec2(0.,-.808927-.47*mix(.28,.14,(p.z-.037)/.32)),.436332*applied.z);
    return p;
}
out vec3 local, point;
flat out int material;
void main(){
#if defined(BACKGROUND) || defined(VOLUME)
    local=vec3((gl_VertexID==1?3.:-1.),(gl_VertexID==2?3.:-1.),0.);
    gl_Position=vec4(local.xy,.99999,1.);
#elif defined(AIRFRAME_SHADOW)
    gl_Position=vec4(sunView(body*pose(position)),1.);
    if(kind==10.) gl_Position=vec4(0.,0.,2.,1.); // disc is an optical blur
#elif defined(SHADOW)
    vec3 p=position*.125;
    gl_Position=vec4(shadowXY(p)*2.-1.,.8-p.z/300.,1.);
#else
    local=position;
    material=int(kind);
#ifdef FLOW
    local=vec3(kind,hinge,0.);
    point=position;
#elif defined(AIRCRAFT)
    local=pose(position);
    point=centre+body*local;
#elif defined(LAND)
    point=position;
#else
    point=position*.125;
#endif
    vec3 v=transpose(camera)*(point-eye);
    gl_Position=vec4(v.xy*lens-vec2(0.,.11)*v.z,(1.+nearPlane/7500.)*v.z-2.*nearPlane,v.z);
#endif
}
#else
in vec3 local,point;
flat in int material;
out vec4 color;
float noiseAt(vec2 x) {
    return fract(52.982*fract(dot(x,vec2(.06711056,.00583715))));
}
float glow(vec3 v){return pow(max(dot(sun,v),0.),12.);}
vec3 mist(vec3 v) {
    return mix(vec3(.457,.566,.687),vec3(1.,.687,.427),glow(v)*.91);
}
vec3 sky(vec3 v) {
    float a=atan(v.x,v.y);
    float h=asin(clamp(v.z,0.,1.));
    vec3 raw=textureLod(clouds,vec2((a-bearing)/(2.*pi)+.59668,.5-h/pi),.32).rgb;
    float l=dot(raw,vec3(.27,.63,.1));
    float warm=glow(v);
    vec3 dark=vec3(.07,.155,.283);
    vec3 mid=mix(vec3(.57,.641,.713),vec3(.949,.513,.254),warm);
    vec3 bright=vec3(1.,.87,.685);
    vec3 lit=mix(dark,mid,smoothstep(-1.6,1.21,log2(max(.01,l))));
    lit=mix(lit,bright,smoothstep(1.3,4.2,log2(max(.01,l))));
    lit+=.15*(raw/max(.08,l)-1.);
    float d=distance(v,sun);
    lit+=radiance*.068/(d+.083)+vec3(1.,.92,.76)*(1.-smoothstep(.007,.010,d));
    // Let the low cloud bank recede softly into the same haze as the city.
    return mix(mist(v)+radiance*.20*warm,lit,smoothstep(0.,.062,h));
}
vec2 ortho(vec2 xy){return xy*vec2(1.,-1.)/6146.3+.5;}
float light(vec3 p){
    float z=texture(shade,shadowXY(p)).r;
    return smoothstep(-1.,1.,p.z+1.-(.90-z)*600.);
}
vec3 air(vec3 base,vec3 v,float dist){
    float opacity=1.-exp(-dist*.00037);
    vec3 sunwash=radiance*glow(v)*.20;
    vec3 result=mix(base,mist(v)+sunwash,opacity);
    return mix(result,mist(v)+sunwash,smoothstep(2000.,4140.,dist));
}
vec3 ground(vec3 p) {
    vec2 uv=ortho(p.xy);
    vec3 data=texture(photo,uv).rgb;
    float l=dot(data,vec3(.245,.65,.105));
    float shadow=light(p);
    vec3 base=vec3(.008,.025,.060)+data*vec3(.30,.44,.49);
    base+=mix(vec3(-.026),radiance,.07+.49*shadow)*l;
    base+=vec3(.13,.084,.016)*shadow*l*l;
    float bound=max(abs(uv.x-.5),abs(uv.y-.5));
    return mix(base,vec3(.148,.188,.22),smoothstep(.445,.50,bound));
}
float box(vec2 p,vec2 r){return max(abs(p.x)-r.x,abs(p.y)-r.y);}
float paint(vec2 p,vec2 a,vec2 b){
    vec2 d=b-a;
    return length(p-a-d*clamp(dot(p-a,d)/dot(d,d),0.,1.));
}
// Hand-painted black registration on the starboard wing.
bool reg(vec2 p){
    p=(p-vec2(2.84,.14))*1.6;
    float dist=paint(p,vec2(-.99,-.4),vec2(-.72,.4));
    dist=min(dist,paint(p,vec2(-.72,.4),vec2(-.45,-.4)));
    dist=min(dist,paint(p,vec2(-.88,-.11),vec2(-.56,-.11)));
    dist=min(dist,paint(p,vec2(-.24,.4),vec2(-.24,-.4)));
    dist=min(dist,paint(p,vec2(-.24,-.4),vec2(.11,-.4)));
    dist=min(dist,abs(box(p-vec2(.56,0),vec2(.202,.394))));
    dist=min(dist,paint(p,vec2(1.08,-.4),vec2(1.08,.4)));
    dist=min(dist,paint(p,vec2(.945,.28),vec2(1.08,.4)));
    return dist<.057;
}
vec4 cub(vec3 n,vec3 v) {
    float s=max(0.,dot(n,sun)),top=n.z*.5+.5,angle=max(0.,-dot(n,v));
    if(original>0.) {
        float edge=pow(1.-angle,2.);
        return vec4(mix(vec3(.55,.365,.865),vec3(.85,.76,1.),.3*top+.66*edge),
                    min(.91,.54+edge)*original);
    }
#ifdef STUDIO
    float litFraction=1.;
#else
    vec3 uvw=sunView(body*local)*.5+.5;
    uvw.z-=mix(.004,.00085,s);
    float litFraction=0.;
    for(int i=-1;i<=1;i++)for(int j=-1;j<=1;j++)
        litFraction+=texture(occluders,uvw+vec3(i,j,0.)/1024.)/9.;
    if(paintColor.r>0.) litFraction=1.;
#endif
    vec3 reflected=reflect(v,n);
    float spec=pow(max(0.,dot(reflected,sun)),32.)*litFraction;
    vec3 gold=paintColor.r>0.?paintColor:vec3(1.,.58,.058),trim=vec3(.026,.046,.078),white=vec3(.87,.86,.78);
    vec3 pigment=gold;
    float x=abs(local.x),y=local.y,z=local.z;
    if(material==13) pigment=vec3(.88,.93,.91);
    if(material==14) pigment=vec3(.02,.13,.17);
    if(material==2) pigment=trim;
    if(material==3){
        vec3 reflection=sky(reflected);
        return vec4(vec3(.018,.056,.108)+reflection*(.21+.53*pow(1.-angle,3.))+spec*.54,1);
    }
    if(material==4) pigment=vec3(.44,.505,.55);
    if(material==5) {
        if(x>4.67 || (x>4.28&&x<4.46)) pigment=trim;
        if(x>4.56&&x<4.66) pigment=white;
        if(z>.83&&local.x>1.5&&reg(local.xy)) pigment=trim;
        if(local.x<0){
            vec2 uv=local.xy-vec2(-2.87,.08);
            float r=length(uv);
            if(r<.495) pigment=trim;
            if(r<.44&&r>.415) pigment=gold;
            if(abs(uv.x)<.38&&abs(uv.y+abs(uv.x)*.58-.113)<.072) pigment=white;
        }
        if(x>2.&&x<4.74&&(abs(y+.381)<.012||(y<-.38&&abs(x-2.02)<.012))) pigment*=.37;
        if(x<4.6&&x>.55&&abs(y)<.66) {
            float rib=pow(.5+.5*cos(x*29.),8.);
            pigment*=.987+.026*rib;
            if(abs(y-.46)<.007) pigment*=.66;
        }
        if(x<.55&&y>-.51&&y<.51) pigment=trim;
        if(abs(x-.645)<.015) pigment*=.36;
    }
    if(material==6||material==7) return vec4(material==6?vec3(1,.08,.04):vec3(.1,1,.62),1);
    if(material==9) pigment=vec3(.024,.033,.049);
    if(material==10) return vec4(.19,.166,.14,.10);
    if(material==11){
        if(z>.26){
            if(z>.965||y< -4.58) pigment=trim;
            if(abs(z-.841)<.068) pigment=white;
            if(abs(y+4.35)<.013) pigment*=.38;
        }else{
            if(x>1.19) pigment=trim;
            if(abs(y+4.22)<.015) pigment*=.42;
        }
    }
    if(material==12) {
        float seam=.02+.032*abs(y);
        if(abs(z-seam)<.08) pigment=trim;
        if(abs(z-seam-.108)<.022) pigment=white;
        if(y>1.87) pigment=trim;
    }
    float fresnel=pow(1.-angle,3.);
#ifdef STUDIO
    vec3 key=normalize(vec3(.32,.68,.85));
    float strip=pow(max(0.,dot(reflected,key)),16.);
    vec3 lit=pigment*(.35+.24*top+.49*max(0.,dot(n,key))+.30*s);
    lit+=vec3(.62,.85,1.)*(.32*fresnel+.26*strip+.054*top)+vec3(.22,.15,.08)*spec;
    return vec4(lit,1);
#else
    vec3 sh=vec3(.24,.28,.39)+vec3(.48,.43,.36)*top;
    vec3 lit=pigment*(sh+vec3(1.20,.94,.46)*s*litFraction)+vec3(.07,.09,.13)*top*.48;
    lit+=radiance*spec*.68+fresnel*(vec3(.10,.12,.17)+radiance*.53*max(s,glow(v))*litFraction);
    return vec4(lit,1);
#endif
}

#ifdef VOLUME
uniform sampler2D imageTex, depthTex;
uniform sampler3D volumeTex;
uniform vec4 cell; // east, north, local rain, lightning envelope
uniform float seconds;
float billow(vec3 p) {
    vec3 q=p*.00019;
    return textureLod(volumeTex,q,0.).x*.54
         + textureLod(volumeTex,q.zxy*2.18+.31,0.).x*.28
         + textureLod(volumeTex,q.yzx*4.43+.58,0.).x*.13
         + textureLod(volumeTex,q*9.85,0.).x*.05;
}
float cloud(vec3 p){
    float r=length(p.xy/vec2(540.,440.));
    float shape=(1.-smoothstep(.72,1.22,r))*smoothstep(165.,285.,p.z)
               *(1.-smoothstep(740.,1100.,p.z));
    if(shape==0.)return 0.;
    float f=billow(p-vec3(1.7,-.3,1.2)*seconds);
    return smoothstep(.05,.84,shape*.84+f*2.35-1.58);
}
float streaks(vec2 uv, float size, float speed) {
    vec2 p=uv*vec2(size,size*.145);
    p.x+=p.y*.95;
    p.y+=seconds*speed;
    vec2 id=floor(p);
    float h=noiseAt(id);
    vec2 a=fract(p)-vec2(.16+.68*fract(h*38.1),.5);
    return smoothstep(.82,1.,h)*(1.-smoothstep(.0,.11,abs(a.x)))
           *(1.-smoothstep(.0,.48,abs(a.y)));
}
vec3 integrate(vec2 uv){
    vec3 initial=texture(imageTex,uv).rgb;
    // Invert the exact perspective transform used by the geometry passes.
    vec3 ray=camera*vec3((local.xy+vec2(0.,.11))/lens,1.);
    float depth=texture(depthTex,uv).r;
    float farT=min(4000.,length(ray)*nearPlane/(1.+nearPlane/15000.-depth));
    vec3 v=normalize(ray);
    vec3 o=eye-vec3(cell.xy,0.);
    vec3 inv=1./(v+vec3(.0000001));
    vec3 a=(vec3(-660.,-538.,0.)-o)*inv;
    vec3 b=(vec3(660.,538.,1100.)-o)*inv;
    vec3 lo=min(a,b),hi=max(a,b);
    float start=max(0.,max(lo.x,max(lo.y,lo.z)));
    float end=min(farT,min(hi.x,min(hi.y,hi.z)));
    float transmit=1.;
    vec3 scatter=vec3(0.);
    vec3 flash=cell.w*vec3(.43,.56,.86);
    float dusk=dot(v,sun);
    if(end>start){
        float stepSize=max(4.,(end-start)/52.);
        float dist=start+noiseAt(gl_FragCoord.xy)*stepSize;
        for(int i=0;i<52;++i){
            if(dist>=end || transmit<.012)break;
            vec3 p=o+v*dist;
            float d=cloud(p);
            float rain=(1.-smoothstep(.43,1.07,length(p.xy/vec2(540.,440.))))
                       *(1.-smoothstep(350.,810.,p.z));
            float absorb=1.-exp(-stepSize*(.008*d+.0013*rain));
            if(absorb>.0001){
                float lit=d>.01 ? exp(-2.6*cloud(p+sun*55.)-1.8*cloud(p+sun*145.)) : .09;
                vec3 cold=mix(vec3(.085,.135,.215),vec3(.52,.61,.74),smoothstep(150.,990.,p.z));
                vec3 rim=vec3(1.,.72,.47)*lit*(.43+.75*pow(max(dusk,0.),7.));
                scatter+=transmit*absorb*(cold+rim+flash);
                transmit*=1.-absorb;
            }
            dist+=stepSize;
        }
    }
    float rain=cell.z;
    vec3 image=initial*mix(vec3(1.),vec3(.72,.79,.91),rain)+flash*.46;
    vec3 result=image*transmit+scatter;
    vec2 aspect=uv*vec2(lens.y/lens.x,1.);
    result+=rain*vec3(.53,.73,.96)*(.36*streaks(aspect,108.,21.)+.25*streaks(aspect,216.,32.));
    return result;
}
#endif

void main(){
#if defined(FLOW)
    vec3 neutral=vec3(.76,.88,1.);
    vec3 hue=local.x<0.?vec3(1.,.51,.17):vec3(.09,.95,1.);
    color=vec4(mix(neutral,hue,smoothstep(.04,.65,abs(local.x))),local.y);
    if(paintColor.r>0.) color=vec4(paintColor,local.y);
#elif defined(VOLUME)
    color=vec4(integrate(local.xy*.5+.5),1.);
#elif defined(SHADOW) || defined(AIRFRAME_SHADOW)
    color=vec4(0.);
#elif defined(BACKGROUND)
    vec3 v=normalize(camera*vec3((local.xy+vec2(0.,.11))/lens,1.));
#ifdef STUDIO
    vec2 p=eye.xy+v.xy*(-1.5-eye.z)/min(v.z,-.001);
    vec2 g=abs(fract(p+.5)-.5)/max(fwidth(p),vec2(.0001));
    float grid=1.-smoothstep(.15,1.,min(g.x,g.y));
    float dist=length(p);
    float ring=1.-smoothstep(.01,.01+fwidth(dist),abs(dist-5.8));
    vec3 base=mix(vec3(.048,.075,.11),vec3(.13,.21,.275),exp(-dist*.14));
    base+=vec3(.25,.55,.69)*(.2*ring+.088*grid)*exp(-dist*.10);
    float shadeWing=exp(-dot(p*vec2(.24,1.05),p*vec2(.24,1.05)));
    vec2 tail=(p+vec2(0.,1.))*vec2(1.15,.34);
    base*=1.-.63*max(shadeWing,exp(-dot(tail,tail)));
    color=vec4(base*(1.-.21*dot(local.xy,local.xy))+.006*noiseAt(gl_FragCoord.xy),1);
#else
    if(v.z>=0.) color=vec4(sky(v),1);
    else {
        float d=eye.z>0.?min(19000.,-eye.z/v.z):19000.;
        color=vec4(air(ground(eye+d*v),v,d),1);
    }
    color.rgb*=1.025-.15*dot(local.xy,local.xy);
    color.rgb+=(noiseAt(gl_FragCoord.xy)-.5)*.009;
#endif
#else
    vec3 v=normalize(point-eye);
#ifdef AIRCRAFT
    vec3 n=body*normalize(cross(dFdx(local),dFdy(local)));
    color=cub(n,v);
    // Lift shadow detail for the tracking camera looking into the sky.
    if(nearPlane>1.) color.rgb=pow(max(color.rgb,vec3(0.)),vec3(.76))*1.28;
#elif defined(LAND)
    vec3 n=normalize(cross(dFdx(point),dFdy(point)));
    vec3 base=ground(point)*clamp(1.+.65*(dot(n,sun)-sun.z),.66,1.28);
    color=vec4(air(base,v,length(point-eye)),1.);
#else
    vec3 n=normalize(cross(dFdx(point),dFdy(point)));
    bool roof=abs(n.z)>.65;
    vec2 facade=vec2(dot(vec2(-n.y,n.x),point.xy),point.z);
    vec2 cell=facade/vec2(3.2,3.1);
    float diffuse=max(0.,dot(sun,n));
    float visibility=light(point);
    vec3 base=vec3(.088,.125,.178);
    if(roof){
        base=ground(point)*.94;
    }else{
        base+=(.92*diffuse*visibility+.04)*vec3(.81,.46,.244);
        base*=.7+.3*smoothstep(0.,12.,point.z);
        base+=radiance*.08*pow(max(dot(reflect(v,n),sun),0.),6.);
        vec2 uv=abs(fract(cell)-.5);
        if(uv.x<.245&&uv.y<.24) {
            base*=.62;
            if(noiseAt(floor(cell))>.89) base+=vec3(.72,.36,.10);
        }
    }
    color=vec4(air(base,v,length(point-eye)),1.);
#endif
#endif
}
#endif
