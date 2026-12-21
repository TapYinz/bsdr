// SPDX-License-Identifier: GPL-3.0-or-later
// Run only on an idle receiver. No samples are written to disk.
#include <rtl-sdr.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <stdlib.h>
#include <assert.h>
#include <string.h>
int main(int argc, char **argv) {
    if(argc!=3) return 2;
    int fd=open(argv[1],O_RDWR);
    assert(fd>=0);
    rtlsdr_dev_t *radio=NULL;
    assert(!rtlsdr_open_fd(&radio,fd));
    unsigned rates[]={1024000,1536000,2048000,2400000,2560000,2880000,3200000,1536000};
    for(int j=0;j<8;j++) {
        assert(!rtlsdr_set_sample_rate(radio,rates[j]));
        assert(!rtlsdr_set_center_freq(radio,strtoul(argv[2],NULL,10)));
        assert(!rtlsdr_reset_buffer(radio));
        unsigned char buf[16384];
        int total=0,constant=0,shorts=0;
        while(total<2*rates[j]){
            int n=0;
            assert(!rtlsdr_read_sync(radio,buf,sizeof buf,&n));
            assert(n>0); if(n!=sizeof buf) ++shorts; if(n>32 && !memcmp(buf,buf+16,16)) ++constant;
            total+=n;
        }
        printf("requested=%u actual=%u bytes=%d repeated=%d short=%d\n",rates[j],rtlsdr_get_sample_rate(radio),total,constant,shorts);
        fflush(stdout);
    }
    rtlsdr_close(radio);
    close(fd);
}
