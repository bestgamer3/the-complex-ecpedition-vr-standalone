#ifndef STEADY_HEAD_H
#define STEADY_HEAD_H
/* Reject isolated, physically implausible pose discontinuities. Compare
   rotation matrices, not Euler angles, so crossing +/-180 is not a spike.
   Accept a second consistent sample after >=8ms, or a fresh sample after a
   long gap. Do not low-pass normal movement or cap its angular velocity. */
typedef struct {float accepted[3][4],pending[3][4];unsigned stamp,pending_stamp;int ready,pending_ready;} SteadyHead;
static void steady_copy(float a[3][4],const float b[3][4]){for(int i=0;i<3;i++)for(int j=0;j<4;j++)a[i][j]=b[i][j];}
static int steady_near(const float a[3][4],const float b[3][4],unsigned elapsed){
 float dt=(float)(elapsed>100?100:elapsed);
 /* Deliberately generous bounds: 25 degrees + 1200 deg/s and
    10cm + 4m/s. Normal rapid movement passes unchanged. */
 float degrees=25.0f+1.2f*dt,meters=.10f+.004f*dt;
 float trace=0,distance2=0;
 for(int i=0;i<3;i++){for(int j=0;j<3;j++)trace+=a[i][j]*b[i][j];float x=a[i][3]-b[i][3];distance2+=x*x;}
 return trace>=1.0f+2.0f*cosine(degrees)&&distance2<=meters*meters;
}
static int steady_accept(SteadyHead *s,const float m[3][4],unsigned now,int reset){
 if(!s->ready||reset||(unsigned)(now-s->stamp)>100||steady_near(s->accepted,m,now-s->stamp))goto accept;
 if(s->pending_ready){unsigned age=now-s->pending_stamp;
  if(age<=50&&steady_near(s->pending,m,age)){if(age>=8)goto accept;return 0;}
 }
 steady_copy(s->pending,m);s->pending_stamp=now;s->pending_ready=1;return 0;
 accept:steady_copy(s->accepted,m);s->stamp=now;s->ready=1;s->pending_ready=0;return 1;
}
#endif
