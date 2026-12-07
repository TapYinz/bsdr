// SPDX-License-Identifier: GPL-3.0-or-later
#include <dsd-neo/core/state.h>
#include <dsd-neo/core/opts.h>
#include <dsd-neo/protocol/p25/p25_trunk_sm.h>
#include <dsd-neo/protocol/p25/p25_frequency.h>
extern int bsdr_multi_control_worker(void);
extern void bsdr_multi_grant(uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t);
extern void __real_p25_sm_event(p25_sm_ctx_t*,dsd_opts*,dsd_state*,const p25_sm_event_t*);
void __wrap_p25_sm_event(p25_sm_ctx_t* ctx,dsd_opts* opts,dsd_state* state,const p25_sm_event_t* e) {
    if(bsdr_multi_control_worker() && e && e->type==P25_SM_EV_GRANT) {
        if(e->is_group && e->tg>0 && e->data_call_override!=1 && !(e->data_call_override==0 && e->svc_bits>=0 && (e->svc_bits&0x10))) {
            p25_freq_trace_t trace={0};
            long mapped=process_channel_to_freq_trace(opts,state,e->channel,&trace);
            long freq=e->freq_hz>0?e->freq_hz:mapped;
            int phase=trace.use_tdma && p25_channel_type_is_tdma(trace.chan_type)?2:1;
            if(phase==2 && p25_channel_type_slots_per_carrier(trace.chan_type)!=2)return;
            bsdr_multi_grant(freq,e->tg,e->src,e->svc_bits>=0 && (e->svc_bits&0x40),phase,phase==2?e->channel&1:0,state->p2_wacn,state->p2_sysid,state->nac);
        }
        return;
    }
    __real_p25_sm_event(ctx,opts,state,e);
}
