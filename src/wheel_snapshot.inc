// Read-only collection for the script-thread HUD, wheel diagnostics and CSV.
// Independent of the input device, menu and telemetry writer. Never used for motor torque.
// These two optional native readings apply to the vehicle as a whole.
// The contact material can still describe the solid ground under water.
void sample_water(vise::NativeHandle vehicle,motorsport::contact::Motion& motion) {
    namespace E=vise::natives::ENTITY;
    if(!state.water_natives.has_value()){
        uint64_t wet{},level{};
        state.water_natives=state.host.resolve_native_name("ENTITY::IS_ENTITY_IN_WATER",&wet)==VISE_OK&&
            wet==E::IS_ENTITY_IN_WATER&&
            state.host.resolve_native_name("ENTITY::GET_ENTITY_SUBMERGED_LEVEL",&level)==VISE_OK&&
            level==E::GET_ENTITY_SUBMERGED_LEVEL;
    }
    if(!*state.water_natives)return;
    vise::NativeCall c;
    const auto scalar=[&](uint64_t hash){
        c.reset();
        return c.push_handle(vehicle)&&state.host.invoke_native(hash,c)==VISE_OK&&
               c.ctx.return_count>=1&&c.ctx.return_count<=VISE_NATIVE_MAX_RETURNS;
    };
    if(scalar(E::IS_ENTITY_IN_WATER))motion.in_water=c.return_bool();
    if(scalar(E::GET_ENTITY_SUBMERGED_LEVEL)){
        const auto level=c.return_f32();
        if(std::isfinite(level))motion.submerged=level;
    }
}

void sample_contacts() {
    namespace C=motorsport::contact;
    namespace io=motorsport::diagnostic_io;
    const auto tick=GetTickCount64();
    if(!state.map_validated||!state.manual||!io::present(L"enable-diagnostics")||
       !io::present(L"enable-wheel-samples")||io::present(L"top-speed-cancel")||
       io::failed()||state.contact_frames>=C::frame_limit){
        state.contacts.clear();
        if(state.contact_recording){
            state.contact_recording=false;
            std::ostringstream stopped;
            stopped<<"token="<<state.token<<"\ntick_ms="<<tick<<"\nstate="
                   <<(state.contact_frames>=C::frame_limit?"limit":"stopped")
                   <<"\nframes="<<state.contact_frames<<"\nwheels=0\n";
            (void)io::replace(state.dir/"wheel-samples-status.txt",stopped.str());
        }
        return;
    }
    if(tick-state.contact_tick<50)return;
    state.contact_tick=tick;
    state.contact_recording=true;
    const char* unavailable{};
    const auto driver=motorsport::VehicleResolver(state.host).read_driver_vehicle(true,&unavailable);
    const char* reason=driver?"backend-unavailable":unavailable;
    std::optional<C::Snapshot> sample;
    if(driver){
        if(auto* backend=state.manual->ready_backend()){
            reason="no-wheel-list";
            if(const auto set=backend->observe_wheels(driver->vehicle)){
                reason="invalid-snapshot";
                sample=C::Probe{&motorsport::TopSpeedBackend::copy}.read(set->image,set->component,set->first_wheel);
            }
        }
    }
    if(sample){
        const auto run=state.contacts.publish(driver->vehicle,driver->model,tick,std::move(*sample));
        const auto* frame=state.contacts.current(driver->vehicle,driver->model,tick);
        if(!frame)return;
        std::ostringstream csv;
        csv.imbue(std::locale::classic());
        if(!state.contact_frames)csv<<C::header;
        csv<<std::setprecision(9);
        C::Motion motion{run,driver->velocity.x,driver->velocity.y,driver->forward.x,driver->forward.y};
        sample_water(driver->vehicle,motion);
        C::rows(csv,*frame,tick,driver->model,driver->speed_mps,motion);
        if(!io::append(state.dir/("wheel-samples-"+state.token+".csv"),csv.str()))return;
        ++state.contact_frames;
        reason=state.contact_frames==C::frame_limit?"limit":"sampling";
    }else state.contacts.clear();
    if(tick-state.contact_report<250&&state.contact_frames<C::frame_limit)return;
    state.contact_report=tick;
    std::ostringstream status;
    status<<"token="<<state.token<<"\ntick_ms="<<tick<<"\nstate="<<reason
          <<"\nframes="<<state.contact_frames<<"\nwheels="<<(sample?sample->count:0)<<'\n';
    (void)io::replace(state.dir/"wheel-samples-status.txt",status.str());
}
