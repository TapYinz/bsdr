#include "control_recovery.hpp"
#define main bsdr_application_main
#include "bsdr.cpp"
#undef main
int main() {
    ControlRecovery recovery;recovery.reset(10);
    assert(!recovery.observe(24,false,false));assert(recovery.observe(25,false,false));assert(!recovery.observe(26,false,false));
    recovery.reset(30);assert(!recovery.observe(46,false,true));assert(!recovery.observe(60,false,false));assert(recovery.observe(61,false,false));
    recovery.reset(70);assert(!recovery.observe(85,true,false));assert(!recovery.observe(99,false,false));assert(recovery.observe(100,false,false));
    // One primary control has identical mouse/keyboard action routing. Selection
    // never starts the decoder, and a running receiver can always be stopped.
    Model primary;primary.nativeInput=true;primary.settings[0].value="";
    assert(primary.primaryAction()=="Select");
    assert(primary.activatePrimary() && primary.profileSelectorOpen && !primary.decoderToggleRequested);
    assert(primary.profileSelectorIndex==1); // New profile on a blank installation.
    assert(primary.key(" ") && primary.wizard.active && !primary.decoderToggleRequested);
    assert(!primary.activatePrimary());primary.key("escape");
    primary.externalInput=true;assert(primary.primaryAction()=="Start");
    assert(primary.key(" ") && primary.decoderToggleRequested);primary.decoderToggleRequested=false;
    primary.externalInput=false;primary.settings[0].value="854.5625";
    assert(primary.primaryAction()=="Start");
    primary.begin(14);assert(primary.primaryAction()=="Select");
    primary.decoderState="Running";assert(primary.primaryAction()=="Stop");
    assert(primary.key(" ") && primary.decoderToggleRequested && primary.profileSelectorOpen);
    primary.decoderToggleRequested=false;primary.decoderState="Stopped";
    assert(primary.activatePrimary() && !primary.profileSelectorOpen && !primary.decoderToggleRequested);
    primary.decoderState="Stopping";assert(primary.primaryAction()=="Wait" && !primary.activatePrimary());
    primary.recalibrationPending=true;assert(primary.primaryAction()=="Cancel" && primary.activatePrimary());
    primary.recalibrationPending=false;primary.decoderToggleRequested=false;primary.decoderState="Calibrating";
    assert(primary.primaryAction()=="Cancel" && primary.key(" ") && primary.decoderToggleRequested);
    primary.decoderToggleRequested=false;primary.decoderState="Stopped";
    assert(primary.begin(0) && !primary.activatePrimary());primary.key("escape");
    primary.page=2;primary.focus=1;primary.aliases={{37,{"Fire",false}}};
    assert(primary.key(" ") && primary.aliases[37].listening && !primary.decoderToggleRequested);
    assert(primary.activatePrimary() && primary.decoderToggleRequested && primary.aliases[37].listening);
    View view;Simulation simulation;int position=-1;
    for(const auto* state:{"Stopped","Starting","Running","Stopping","Calibrating","Failed"}) {
        primary.decoderState=state;auto screen=view.render(primary,simulation,80,20);
        assert(view.decoderButton && view.decoderButton->w==14);
        if(position<0)position=view.decoderButton->x;
        assert(view.decoderButton->x==position);
        string label;for(int x=position;x<position+14;++x)label+=screen.cells[x].text;
        assert(label.find("Space "+primary.primaryAction())!=string::npos);
    }
    Model m;m.nativeInput=true;
    m.focus=0;m.page=3;m.key("up");assert(m.volumeDelta==5);m.key("down");assert(m.volumeDelta==0);
    m.focus=1;m.page=2;m.key("up");assert(m.volumeDelta==0);
    m.key("f9");m.key("up");assert(m.volumeDelta==0);m.key("escape");

    ManualProfile a;a.name="A";a.system="A";a.category="Public Safety";a.sites={{"South",{"854.5625"},{},{},{}},{"North",{"853.5"},{},{},{}}};
    auto b=a;b.name="B";b.system="B";
    m.profiles={a,b};m.settings[14].choices={"None","A","B"};m.settings[14].value="A";
    m.decoderState="Running";m.previewSite(1);assert(m.siteSelected==0);
    m.key("e");m.key("down");m.key("enter");assert(m.value("Profile")=="A" && !m.profileSelectionChanged);
    m.decoderState="Stopped";m.key("enter");assert(m.value("Profile")=="B" && m.profileSelectionChanged);
    assert(m.begin(0));m.editor->pending="854.56250";assert(m.commit() && m.value("Frequency")=="854.5625");
    assert(m.begin(0));m.editor->pending="851.000";assert(!m.commit());m.key("escape");
    m.decoderState="Running";m.key("e");m.profileSelectorIndex=static_cast<int>(m.settings[14].choices.size())+2;
    m.key("enter");assert(m.page==2 && !m.profileSelectorOpen);
    m.decoderState="Stopped";m.focus=1;m.page=3;
    assert(m.key("\\") && m.wizard.active && m.wizard.selectingSite);
    assert(m.wizard.draft.sites.size()==2);m.key("down");m.key("enter");
    assert(!m.wizard.selectingSite && m.wizard.siteIndex==1 && m.wizard.values[2]=="North");
    m.key("backtab");assert(m.wizard.selectingSite);m.key("escape");
    m.decoderState="Running";assert(m.key("\\") && !m.wizard.active);m.decoderState="Stopped";
    assert(systemAliasPath("/tmp",a)!=systemAliasPath("/tmp",b));
    b.name="Different listening profile";b.system="A";assert(systemAliasPath("/tmp",a)==systemAliasPath("/tmp",b));
    ProfileWizard wizard;wizard.begin(&a,0);assert(wizard.validated().sites.size()==2);
    wizard.values[3]="854.5625,854.56250";bool rejected=false;try{wizard.validated();}catch(...){rejected=true;}assert(rejected);
    wizard.begin(&a,2);wizard.values[2]="Hill";wizard.values[3]="851.5";wizard.values[6]="BEE00/3AA/1/7";
    assert(wizard.validated().sites.size()==3);
    for(const auto* invalid:{"BEE00/3AA/1", "BEE00/3AA/100/7", "FFFFF/FFFF/1/1"}){rejected=false;try{parseSiteIdentity(invalid);}catch(...){rejected=true;}assert(rejected);}
    wizard.key("escape");assert(!wizard.active);
    std::cout<<"PASS running-switch guard, shared-system catalogs, distinct-system isolation, wizard validation/site addition/cancel\n";
}
