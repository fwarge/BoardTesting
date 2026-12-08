"""直接约束最大电压误差的离线探索，5变量小规模内点LP；不操作硬件。"""
from pathlib import Path
import json
import math

ROOT=Path(__file__).resolve().parents[1]
file=ROOT/'docs/calibration16_probe_joint_voltage_after_D125.py'
source=file.read_text();scope={'__file__':str(file),'__name__':'joint_core_only'}
exec(compile(source.split('\nmodels={}')[0],'joint_core_for_minimax','exec'),scope)
configs=scope['configs'];residuals=scope['residuals'];initial_fit=scope['fit'];summarize=scope['summarize'];OUT=scope['OUT']


def linear_solve(matrix,rhs):
    n=len(rhs);a=[row.copy()+[value] for row,value in zip(matrix,rhs)]
    for j in range(n):
        p=max(range(j,n),key=lambda k:abs(a[k][j]));assert abs(a[p][j])>1e-20
        a[p],a[j]=a[j],a[p];v=a[j][j]
        for k in range(j,n+1):a[j][k]/=v
        for i in range(n):
            if i==j:continue
            v=a[i][j]
            for k in range(j,n+1):a[i][k]-=v*a[j][k]
    return [row[-1] for row in a]


def lp_step(errors,jacobian,coefficients):
    n=len(coefficients);scales=[max(max(abs(row[j]) for row in jacobian),1e-5) for j in range(n)]
    inequalities=[]
    for error,row in zip(errors,jacobian):
        basis=[v/s for v,s in zip(row,scales)]
        inequalities.append((basis+[-1.],-error))
        inequalities.append(([-v for v in basis]+[-1.],error))
    # 常规频率范围及端外0频钳位处的增益须保持既有0.95～1.10边界。
    for k in range(101):
        x=k/100.;features=[1.,x,x*x,x*x*x]
        gain=1+sum(c*v for c,v in zip(coefficients,features))
        basis=[v/s for v,s in zip(features,scales)]+[0.]
        inequalities.append((basis,1.10-gain))
        inequalities.append(([-v for v in basis],gain-.95))
    point=[0.]*n+[max(map(abs,errors))+.1]
    def state(p,mu,with_hessian=False):
        gradient=[0.]*(n+1);gradient[-1]=1.;hessian=[[0.]*(n+1) for _ in range(n+1)]
        objective=p[-1];slacks=[]
        for a,b in inequalities:
            slack=b-sum(x*y for x,y in zip(a,p))
            if slack<=0:return None
            slacks.append(slack);objective-=mu*math.log(slack)
            if not with_hessian:continue
            w=mu/slack
            for i in range(n+1):
                gradient[i]+=w*a[i]
                for j in range(i,n+1):hessian[i][j]+=w*a[i]*a[j]/slack
        if with_hessian:
            for i in range(n+1):
                for j in range(i):hessian[i][j]=hessian[j][i]
                hessian[i][i]+=1e-14
        return objective,gradient,hessian,slacks
    for gap in [.1,.01,.001,.0001,.00001,.000001]:
        mu=gap/len(inequalities)
        for iteration in range(24):
            old,gradient,hessian,_=state(point,mu,True)
            delta=linear_solve(hessian,[-g for g in gradient])
            directional=sum(g*d for g,d in zip(gradient,delta))
            if -directional<1e-11:break
            step=1.
            for _ in range(45):
                candidate=[x+step*d for x,d in zip(point,delta)]
                result=state(candidate,mu)
                if result is not None and result[0]<=old+.01*step*directional:
                    point=candidate;break
                step*=.5
            else:break
    return [point[j]/scales[j] for j in range(n)],point[-1]


def optimize(part):
    model='frequency_cubic';coef=initial_fit(part,model);history=[]
    for outer in range(4):
        records=residuals(part,model,coef);errors=[r[0] for r in records]
        columns=[];epsilon=.001
        for j in range(4):
            c=coef.copy();c[j]+=epsilon;values=residuals(part,model,c)
            columns.append([(v[0]-r[0])/epsilon for v,r in zip(values,records)])
        jacobian=[[column[i] for column in columns] for i in range(len(errors))]
        step,t=lp_step(errors,jacobian,coef);old=max(map(abs,errors));accepted=False
        for scale in [1.,.5,.25,.125,.0625]:
            c=[x+scale*d for x,d in zip(coef,step)];values=residuals(part,model,c)
            if max(abs(r[0]) for r in values)<old:
                coef=c;accepted=True;break
        history.append({'iteration':outer,'actual_max_error_before_mv':old,'LP_predicted_max_error_mv':t,'accepted':accepted})
        if not accepted:break
    return coef,history,residuals(part,model,coef)


coef,history,records=optimize(configs)
training=summarize(records);print(json.dumps({'training_complete':training},ensure_ascii=False),flush=True)
held=[]
for i,c in enumerate(configs):
    local,_,_=optimize([other for j,other in enumerate(configs) if j!=i])
    result={'configuration':c['names'],**summarize(residuals([c],'frequency_cubic',local))}
    held.append(result)
    print(json.dumps({'held_out':c['names'],'max_error_mv':result['max_voltage_error_mv']},ensure_ascii=False),flush=True)
critical=[0.,1.]
a=3*coef[3];b=2*coef[2];c=coef[1];d=b*b-4*a*c
if d>=0 and a!=0:
    critical.extend(x for x in [(-b+math.sqrt(d))/(2*a),(-b-math.sqrt(d))/(2*a)] if 0<x<1)
gains=[1+sum(v*x**j for j,v in enumerate(coef)) for x in critical]
result={'method':'逐次线性化，直接minimize max(abs(component/Upp/RMS residual))；内点LP不调用外部依赖',
        'coefficients_delta_gain':coef,'training':training,'history':history,'leave_one_configuration_out':held,
        'held_out_max_voltage_error_mv':max(r['max_voltage_error_mv'] for r in held),
        'training_gain_extrema_range':[min(gains),max(gains)],
        'physical_configs':10,'batches':11,'rows':352,'D117_repeat_grouped_with_D117':True,
        'diagnostics_used_for_exploratory_fit':True,'independent_validation':False,'V_points_used':False,
        'amplitude_acceptance_window_unchanged':True,'production_changed':False,'flash_written':False,
        'ready_for_staged_build':training['all_within_1mv'] and all(r['all_within_1mv'] for r in held)
                              and min(gains)>=.95 and max(gains)<=1.10}
(OUT/'direct_minimax_voltage.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps({'ready_for_staged_build':result['ready_for_staged_build'],'held_out_max':result['held_out_max_voltage_error_mv']},ensure_ascii=False))
