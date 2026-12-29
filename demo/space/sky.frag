#version 330 core
in vec2 uv;
out vec4 color;
uniform vec4 slopes, rotation;
uniform vec3 eye;
uniform float time;

vec3 rotate(vec3 v) {
    return v+2.*cross(rotation.xyz,cross(rotation.xyz,v)+rotation.w*v);
}
float hash(vec3 p) {
    p=fract(p*vec3(.1031,.1030,.0973));
    p+=dot(p,p.yzx+33.33);
    return fract((p.x+p.y)*p.z);
}
float noise3(vec3 p) {
    vec3 i=floor(p), f=fract(p);
    f=f*f*(3.-2.*f);
    vec2 ab=vec2(0,1);
    return mix(mix(mix(hash(i),hash(i+ab.yxx),f.x),
                   mix(hash(i+ab.xyx),hash(i+ab.yyx),f.x),f.y),
               mix(mix(hash(i+ab.xxy),hash(i+ab.yxy),f.x),
                   mix(hash(i+ab.xyy),hash(i+ab.yyy),f.x),f.y),f.z);
}
float cloud(vec3 p) {
    float a=0.;
    for(int i=0;i<5;i++){
        a+=noise3(p)*(.52*exp2(-float(i)));
        p=p.yzx*2.08+7.13;
    }
    return a;
}
vec3 stars(vec3 d,float density,float width) {
    vec3 p=d*density, id=floor(p);
    float h=hash(id);
    vec3 offset=fract(p)-.2-.6*vec3(hash(id+4.),hash(id+8.),hash(id+12.));
    float l=dot(offset,offset);
    float power=pow(h,14.)*(exp(-l/width)*4.+.09*exp(-l/(width*9.)));
    return power*mix(vec3(.43,.69,1),vec3(1,.76,.5),hash(id+1.));
}
const vec3 sun=vec3(.742,.371,-.558);
vec3 sky(vec3 d) {
    float f=cloud(d*3.2);
    float lane=dot(d,normalize(vec3(.42,.89,.24)))+.55*(f-.5);
    float gas=exp(-lane*lane*12.)*pow(f,3.);
    vec3 c=vec3(.001,.002,.009);
    c+=gas*mix(vec3(.52,.09,.65),vec3(.03,.52,.87),smoothstep(.28,.65,noise3(d*4.)));
    c+=stars(d,77.,.006)+stars(d,184.,.016)*.48+stars(d,370.,.038)*.18;
    float r=length(d-sun);
    return c+vec3(1,.69,.36)*(.008/(.001+r*r)+6.*exp(-r*r*2000.));
}

// Intersect a sphere and its tilted ring plane independently, including
// the planet's shadow on the annulus and the near arc crossing the disc.
void planet(inout vec3 c, inout float depth, vec3 d, vec3 center, float radius,
            vec3 tint, bool ringed) {
    float t=dot(d,center);
    if(t<0.) return;
    vec3 closest=d*t-center;
    float r=length(closest)/radius;
    if(r>2.45) return;
    vec3 axis=normalize(vec3(-.32,1.,.32));
    if(r<1.) {
        float hit=t-radius*sqrt(1.-r*r);
        if(hit<depth) {
            depth=hit;
            vec3 n=(d*hit-center)/radius;
            float light=max(0.,dot(n,sun));
            float lat=dot(n,axis);
            float turbulence=cloud(n*7.+time*.009);
            float bands=noise3(vec3(35.*lat+3.*turbulence,2.,5.));
            vec3 albedo=mix(tint,vec3(.94,.78,.62),.65*bands);
            if(!ringed) albedo=mix(tint*.24,tint*1.6,smoothstep(.33,.69,turbulence));
            float rim=pow(1.-max(0.,dot(n,-d)),3.);
            c=albedo*(.022+light)+(.14+light)*rim*vec3(.4,.8,1.4);
        }
    } else if(t<depth) {
        c+=vec3(.12,.42,.8)*exp(-45.*(r-1.))*(.15+max(0.,dot(closest/radius,sun)));
    }
    if(!ringed || abs(dot(d,axis))<.0001) return;
    float dist=dot(center,axis)/dot(d,axis);
    vec3 p=(d*dist-center)/radius;
    float u=length(p);
    if(dist>0. && dist<depth && u>1.22 && u<2.32) {
        float grain=noise3(vec3(u*155.,0.,1.));
        float a=smoothstep(1.22,1.32,u)*(1.-smoothstep(2.15,2.32,u));
        a*=smoothstep(.018,.04,abs(u-1.82))*(.35+.55*grain);
        float shadow=dot(p,sun)<0. ? smoothstep(.96,1.02,length(cross(p,sun))) : 1.;
        c=mix(c,vec3(.88,.64,.41)*(.05+.72*shadow)*(.55+grain),a);
    }
}
void main() {
    vec2 xy=mix(slopes.xy,slopes.zw,uv);
    vec3 d=rotate(normalize(vec3(xy,-1)));
    vec3 c=sky(d);
    float depth=1e6;
    float z=mod(time*3.,270.);
    for(int i=-1;i<=1;i++) {
        float base=z+270.*float(i);
        planet(c,depth,d,vec3(-57.,-13.5,base-87.)-eye,24.,vec3(.86,.29,.09),true);
        planet(c,depth,d,vec3(36.,21.,base-160.)-eye,15.,vec3(.1,.55,.88),false);
        planet(c,depth,d,vec3(-24.,18.,base-222.)-eye,8.,vec3(.42,.31,.52),false);
    }
    color=vec4(c/(1.+c),1.);
}
