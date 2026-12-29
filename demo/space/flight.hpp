#pragma once
#include <cmath>
#include <sstream>
#include <algorithm>

GLuint program(const char *vert, const char *frag) {
    GLuint p=glCreateProgram();
    for (auto type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        GLuint shader=glCreateShader(type);
        auto source=type==GL_VERTEX_SHADER ? vert : frag;
        glShaderSource(shader,1,&source,nullptr);
        glCompileShader(shader);
        GLint ok;
        glGetShaderiv(shader,GL_COMPILE_STATUS,&ok);
        if (!ok) {
            char log[4096];
            glGetShaderInfoLog(shader,sizeof(log),nullptr,log);
            fprintf(stderr,"%s\n",log);
            exit(1);
        }
        glAttachShader(p,shader);
        glDeleteShader(shader);
    }
    glLinkProgram(p);
    GLint ok;
    glGetProgramiv(p,GL_LINK_STATUS,&ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p,sizeof(log),nullptr,log);
        fprintf(stderr,"%s\n",log);
        exit(1);
    }
    return p;
}

struct Flight {
    GLuint sky, dust, vao, fbo;
    Flight() {
        std::ifstream file("demo/space/sky.frag");
        std::stringstream source;
        source << file.rdbuf();
        sky=program(R"(#version 330 core
            out vec2 uv;
            void main(){
                uv=vec2((gl_VertexID<<1)&2,gl_VertexID&2);
                gl_Position=vec4(uv*2.-1.,0.,1.);
            })",source.str().c_str());
        dust=program(R"(#version 330 core
            uniform vec4 slopes, rotation;
            uniform vec3 eye;
            uniform float time;
            out float intensity;
            float rand(float x){return fract(sin(x*71.37)*43758.54);}
            void main(){
                float id=float(gl_VertexID)+1.;
                float a=rand(id)*6.283185;
                float r=2.+12.*rand(id+.1);
                vec3 pos=vec3(r*cos(a),r*sin(a),mod(rand(id+.2)*44.+3.*time,44.)-22.);
                intensity=(1.-smoothstep(14.,22.,length(pos)))*(.15+.65*rand(id+.3));
                vec3 v=pos-eye;
                vec3 q=-rotation.xyz;
                v+=2.*cross(q,cross(q,v)+rotation.w*v);
                vec2 scale=slopes.zw-slopes.xy;
                gl_Position=vec4((2.*v.xy+v.z*(slopes.zw+slopes.xy))/scale,0.,-v.z);
                gl_PointSize=clamp(20./length(v),1.5,7.);
            })",R"(#version 330 core
            in float intensity;
            out vec4 color;
            void main(){
                vec2 p=gl_PointCoord-.5;
                color=vec4(vec3(.47,.78,1.)*intensity*exp(-14.*dot(p,p)),0.);
            })");
        glGenVertexArrays(1,&vao);
        glBindVertexArray(vao);
        glGenFramebuffers(1,&fbo);
        glBindFramebuffer(GL_FRAMEBUFFER,fbo);
        glEnable(GL_FRAMEBUFFER_SRGB);
        glEnable(GL_PROGRAM_POINT_SIZE);
        glBlendFunc(GL_ONE,GL_ONE);
    }
    void render(GLuint image,int size,const XrView &view,float seconds) {
        glFramebufferTexture2D(GL_FRAMEBUFFER,GL_COLOR_ATTACHMENT0,GL_TEXTURE_2D,image,0);
        if(glCheckFramebufferStatus(GL_FRAMEBUFFER)!=GL_FRAMEBUFFER_COMPLETE) exit(2);
        glViewport(0,0,size,size);
        auto q=view.pose.orientation;
        auto e=view.pose.position;
        auto f=view.fov;
        for(auto p : {sky,dust}) {
            glUseProgram(p);
            glUniform4f(glGetUniformLocation(p,"rotation"),q.x,q.y,q.z,q.w);
            glUniform3f(glGetUniformLocation(p,"eye"),e.x,e.y,e.z);
            glUniform4f(glGetUniformLocation(p,"slopes"),tan(f.angleLeft),tan(f.angleDown),
                        tan(f.angleRight),tan(f.angleUp));
            glUniform1f(glGetUniformLocation(p,"time"),seconds);
            if(p==sky) glDrawArrays(GL_TRIANGLES,0,3);
            else {
                glEnable(GL_BLEND);
                glDrawArrays(GL_POINTS,0,1800);
                glDisable(GL_BLEND);
            }
        }
        glFlush();
        if(auto err=glGetError()) { fprintf(stderr,"GL error %x\n",err); exit(2); }
    }
};
