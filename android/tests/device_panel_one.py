from device_single import rotate,tap,wait,inp
for mode in ('portrait','landscape'):
    s=rotate(mode)
    assert s['spectrumPanelRows']==max(5,(s['rows']-1)//4)+2
    assert s['recRight']-s['recLeft']>=11.9*s['cw']
    assert s['recBottom']-s['recTop']>1.3*s['ch']
    tap(s,6,0)
    wait(lambda t,l:t['inputMenu'])
    inp('keyevent','4')
    wait(lambda t,l:not t['inputMenu'])
    print('PASS',mode,'larger Input hit area, Rec bounds and panel height')
