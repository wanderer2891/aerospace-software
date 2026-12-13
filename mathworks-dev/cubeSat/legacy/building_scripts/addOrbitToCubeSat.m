function addOrbitToCubeSat()
%ADDORBITTOCUBESAT Add an Orbit subsystem (two-body + J2) to cubesat_adcs.
%
%   Prerequisites, once:
%       defineCubeSatBuses('Apply', true)   % adds BUS_OrbitState
%   (this script adds the 'orb' parameters from cubesat_params.m to the
%   dictionary itself, so setupCubeSat is not needed)
%
%   Edits the LOADED model in place and does NOT save it. Undo:
%       close_system('cubesat_adcs', 0); load_system('cubesat_adcs');
%   When it looks right: save_system('cubesat_adcs'), then regenerate code.
%
%   New top-level subsystem "Orbit" (continuous, solved by ode4 like the Plant):
%
%     Int_r (IC orb.r0) --r--> OrbitDyn --a--> Int_v (IC orb.v0) --v--> Int_r
%     Clock --t--> OrbitGeo <--r--          r, v, alt, lat, lon, era
%                                     --> BC_OrbitState --> Outport orbitState
%
%   OrbitDyn:  a = -mu r/|r|^3 + J2 term (Earth oblateness: makes the 97.4 deg
%              orbit sun-synchronous, the node drifts ~1 deg/day eastward)
%   OrbitGeo:  Earth rotation angle era = era0 + w_E t, then r in Earth-fixed
%              axes -> geocentric latitude, longitude, altitude above R_E
%
%   At the top level orbitState goes to a Terminator for now: nothing in the
%   attitude loop uses position yet. It is a named test point, so the C API
%   and the UDP telemetry (packet v2) see it as orbitState.r_eci etc.

    mdl = 'cubesat_adcs';
    load_system(mdl);
    O = [mdl '/Orbit'];

    if ~Simulink.data.existsInGlobal(mdl, 'BUS_OrbitState')
        error('BUS_OrbitState not found. Run defineCubeSatBuses(''Apply'', true) first.');
    end
    if getSimulinkBlockHandle(O) ~= -1
        error(['The model already has an Orbit subsystem. To start over: ' ...
               'close_system(''%s'', 0); load_system(''%s'');'], mdl, mdl);
    end
    syncOrbParams(mdl);

    % --- Place the subsystem below everything at the top level ----------------
    blks = find_system(mdl, 'SearchDepth', 1, 'Type', 'Block');
    pos  = cell2mat(get_param(blks, 'Position'));
    x0   = min(pos(:, 1));
    y0   = max(pos(:, 4)) + 60;

    add_block('simulink/Ports & Subsystems/Subsystem', O, ...
        'Position', [x0, y0, x0 + 140, y0 + 80]);
    % Empty the default In1 -> Out1 subsystem
    delete_line(O, 'In1/1', 'Out1/1');
    delete_block([O '/In1']);
    delete_block([O '/Out1']);
    set_param(O, 'Description', ...
        'Orbit of the centre of mass: two-body + J2 in ECI (inertial frame I). Parameters from struct orb.');

    % --- Blocks inside Orbit --------------------------------------------------------
    add_block('simulink/Continuous/Integrator', [O '/Int_r'], ...
        'InitialCondition', 'orb.r0', 'Position', [330, 40, 360, 70]);
    add_block('simulink/Continuous/Integrator', [O '/Int_v'], ...
        'InitialCondition', 'orb.v0', 'Position', [230, 40, 260, 70]);
    add_block('simulink/Sources/Clock', [O '/Clock'], 'Position', [330, 140, 350, 160]);

    addMatlabFunction([O '/OrbitDyn'], [60, 30, 180, 80], ...
        {'function a = OrbitDyn(r, orb)'
         '%ORBITDYN Two-body + J2 gravity acceleration in ECI, m/s^2.'
         '%   a = -mu r/|r|^3 + a_J2, with a_J2 from the Earth''s oblateness:'
         '%   a_J2 = -3/2 J2 mu R_E^2 / |r|^5 * [x(1-5z^2/r^2); y(1-5z^2/r^2); z(3-5z^2/r^2)]'
         'r  = r(:);'
         'rn = norm(r);'
         'z2 = (r(3) / rn)^2;'
         'k  = -1.5 * orb.J2 * orb.mu * orb.R_E^2 / rn^5;'
         'a  = -orb.mu / rn^3 * r + k * [r(1) * (1 - 5*z2); r(2) * (1 - 5*z2); r(3) * (3 - 5*z2)];'}, ...
        {'r'}, {'a', '[3 1]'}, {'orb'});

    addMatlabFunction([O '/OrbitGeo'], [430, 90, 560, 170], ...
        {'function [alt, lat, lon, era] = OrbitGeo(r, t, orb)'
         '%ORBITGEO Altitude, geocentric latitude and longitude from the ECI position.'
         '%   era = Earth rotation angle (Greenwich from X_I) = era0 + w_E t.'
         'r   = r(:);'
         'era = mod(orb.era0 + orb.w_E * t, 2*pi);'
         'x   =  cos(era) * r(1) + sin(era) * r(2);   % Earth-fixed axes'
         'y   = -sin(era) * r(1) + cos(era) * r(2);'
         'lon = atan2(y, x);'
         'lat = atan2(r(3), hypot(x, y));'
         'alt = norm(r) - orb.R_E;'}, ...
        {'r', 't'}, {'alt', '1'; 'lat', '1'; 'lon', '1'; 'era', '1'}, {'orb'});

    add_block('simulink/Signal Routing/Bus Creator', [O '/BC_OrbitState'], ...
        'Inputs', '6', 'Position', [650, 30, 658, 210]);
    set_param([O '/BC_OrbitState'], 'OutDataTypeStr', 'Bus: BUS_OrbitState', ...
        'NonVirtualBus', 'on');
    add_block('simulink/Sinks/Out1', [O '/orbitState'], 'Position', [710, 113, 740, 127]);

    % --- Wiring ----------------------------------------------------------------------
    al = @(src, dst) add_line(O, src, dst, 'autorouting', 'smart');
    % Lines into the Bus Creator carry the bus element names.
    nameLine(al('Int_r/1', 'OrbitDyn/1'), 'r_eci');
    al('Int_r/1', 'OrbitGeo/1');
    al('Int_r/1', 'BC_OrbitState/1');
    nameLine(al('OrbitDyn/1', 'Int_v/1'), 'a');
    nameLine(al('Int_v/1', 'Int_r/1'), 'v_eci');
    al('Int_v/1', 'BC_OrbitState/2');
    nameLine(al('Clock/1', 'OrbitGeo/2'), 't');
    nameLine(al('OrbitGeo/1', 'BC_OrbitState/3'), 'alt');
    nameLine(al('OrbitGeo/2', 'BC_OrbitState/4'), 'lat');
    nameLine(al('OrbitGeo/3', 'BC_OrbitState/5'), 'lon');
    nameLine(al('OrbitGeo/4', 'BC_OrbitState/6'), 'era');

    l = al('BC_OrbitState/1', 'orbitState/1');
    nameLine(l, 'orbitState');
    ph = get_param([O '/BC_OrbitState'], 'PortHandles');
    set_param(ph.Outport(1), 'TestPoint', 'on');

    % --- Top level: Orbit -> Terminator --------------------------------------------------
    add_block('simulink/Sinks/Terminator', [mdl '/Term_orbitState'], ...
        'Position', [x0 + 200, y0 + 30, x0 + 220, y0 + 50]);
    nameLine(add_line(mdl, 'Orbit/1', 'Term_orbitState/1', 'autorouting', 'smart'), 'orbitState');

    % --- Check ------------------------------------------------------------------------------
    fprintf('\nAdded %s (not saved). Updating the diagram...\n', O);
    try
        set_param(mdl, 'SimulationCommand', 'update');
        fprintf('Update diagram OK. Check the layout, then save_system(''%s'').\n', mdl);
    catch err
        fprintf(2, 'Update diagram failed:\n%s\n', err.getReport('basic'));
        fprintf(2, 'Send me the message above. Undo: close_system(''%s'', 0)\n', mdl);
    end
end

% =============================================================================
function syncOrbParams(mdl)
% Adds/updates 'orb' in the dictionary from cubesat_params.m.
    P   = cubesat_params();
    dd  = Simulink.data.dictionary.open(get_param(mdl, 'DataDictionary'));
    sec = getSection(dd, 'Design Data');
    if exist(sec, 'orb')
        setValue(getEntry(sec, 'orb'), P.orb);
        fprintf('Updated orb in %s\n', get_param(mdl, 'DataDictionary'));
    else
        addEntry(sec, 'orb', P.orb);
        fprintf('Added orb to %s\n', get_param(mdl, 'DataDictionary'));
    end
    saveChanges(dd);
end

function addMatlabFunction(path, pos, codeLines, inputs, outputs, params)
% MATLAB Function block with the given code. outputs: {name, size} rows.
    add_block('simulink/User-Defined Functions/MATLAB Function', path, 'Position', pos);
    rt = sfroot;
    ch = rt.find('-isa', 'Stateflow.EMChart', 'Path', path);
    ch.Script = strjoin(codeLines, newline);

    want = [inputs(:); outputs(:, 1); params(:)];
    % Remove data left from the template (u, y) if the signature sync kept them
    d = ch.find('-isa', 'Stateflow.Data');
    for k = 1:numel(d)
        if ~any(strcmp(d(k).Name, want))
            d(k).delete;
        end
    end
    for k = 1:numel(inputs)
        x = getData(ch, inputs{k});
        x.Scope = 'Input';
        x.Port  = k;
    end
    for k = 1:size(outputs, 1)
        x = getData(ch, outputs{k, 1});
        x.Scope = 'Output';
        x.Port  = k;
        x.DataType = 'double';
        x.Props.Array.Size = outputs{k, 2};
    end
    for k = 1:numel(params)
        x = getData(ch, params{k});
        x.Scope = 'Parameter';
    end
end

function x = getData(ch, name)
    x = ch.find('-isa', 'Stateflow.Data', 'Name', name);
    if isempty(x)
        x = Stateflow.Data(ch);
        x.Name = name;
    end
end

function nameLine(l, name)
    set_param(l, 'Name', name);
end
