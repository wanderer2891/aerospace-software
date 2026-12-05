function telemetryBus_t = createBus_telemetryBus_t(  )
    telemetryBus_t = Simulink.Bus;

    e( 2 ) = Simulink.BusElement;
    e( 2 ).Name = 'var2';
    e( 2 ).Dimensions = [1 1];
    e( 2 ).DataType = 'double';

    e( 1 ) = Simulink.BusElement;
    e( 1 ).Name = 'var1';
    e( 1 ).Dimensions = [1 1];
    e( 1 ).DataType = 'double';

    telemetryBus_t.Elements = e;
    return;
end

