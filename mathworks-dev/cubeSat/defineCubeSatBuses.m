function buses = defineCubeSatBuses(varargin)
%DEFINECUBESATBUSES Bus objects for the cubesat_adcs interfaces (proposal).
%   buses = defineCubeSatBuses()                 builds the Simulink.Bus
%       objects and prints a summary table. Nothing is written anywhere.
%   defineCubeSatBuses('Apply', true)            also adds/updates them in
%       the Design Data section of cubesat_adcs_data.sldd and saves the
%       dictionary. The model itself is NOT touched.
%
%   One bus per producer interface, one sample time per bus. Simulink needs
%   a single sample time for every element of a nonvirtual bus, and
%   nonvirtual buses are what codegen turns into C structs (typedef
%   BUS_<name> in cubesat_adcs_types.h), which the C++ harness and the C API
%   lookup will use.
%
%   Producer                  Bus                   Rate
%   Plant                     BUS_PlantState        continuous (base step)
%   Orbit                     BUS_OrbitState        continuous (base step)
%   Sensors/Gyro              BUS_GyroMeas          Ts_fsw (10 Hz)
%   Sensors/StarTracker       BUS_StarTrackerMeas   Ts_st  (5 Hz)
%   FSW/Guidance              BUS_GuidanceRef       Ts_fsw
%   FSW/MEKF                  BUS_NavEstimate       Ts_fsw
%   FSW/Controller            BUS_ControlCmd        Ts_fsw
%
%   Conventions (same as the rest of the model): SI units, quaternions scalar
%   first [qs; qx; qy; qz], Hamilton product, attitude of body B relative to
%   inertial I. Units use Simulink unit syntax ('1' = dimensionless).
%   Elements with an empty unit are boolean flags; all others are double.
%
%   Vectors are columns [n 1], matching the explicit 3x1/4x1 sizes
%   of the MATLAB Function outputs; scalars are 1. legacy/building_scripts/updateCubeSatToBuses.m
%   inserts a Reshape wherever a source is a 1-D vector.

    p = inputParser;
    p.addParameter('Apply', false, @(x) islogical(x) || isnumeric(x));
    p.addParameter('Dictionary', 'cubesat_adcs_data.sldd', @ischar);
    p.parse(varargin{:});

    buses = struct();

    % --- Plant (truth) --------------------------------------------------------
    buses.BUS_PlantState = mkBus( ...
        'True spacecraft state from the Plant (simulation truth, not visible to FSW).', { ...
        'q_true',  [4 1], '1',     'True attitude quaternion B rel. I, scalar first, unit norm'
        'w_true',  [3 1], 'rad/s', 'True body angular rate, body axes'
        'h_wheel', [3 1], 'N*m*s', 'Total reaction-wheel angular momentum, body axes'
        });

    % --- Orbit (truth) -----------------------------------------------------------
    %   ECI = the model's inertial frame I. Earth rotation angle era is the
    %   angle of Greenwich from X_I (0 at t = 0, see orb.era0).
    buses.BUS_OrbitState = mkBus( ...
        'Orbit of the spacecraft centre of mass (two-body + J2), simulation truth.', { ...
        'r_eci', [3 1], 'm',   'Position in ECI (inertial frame I)'
        'v_eci', [3 1], 'm/s', 'Velocity in ECI'
        'alt',   1,     'm',   'Altitude above a spherical Earth, |r| - orb.R_E'
        'lat',   1,     'rad', 'Geocentric latitude'
        'lon',   1,     'rad', 'Longitude, -pi..pi, east positive'
        'era',   1,     'rad', 'Earth rotation angle (Greenwich from X_I), 0..2*pi'
        });

    % --- Sensors ---------------------------------------------------------------
    buses.BUS_GyroMeas = mkBus( ...
        'Rate gyro output (Farrenkopf model), Ts_fsw.', { ...
        'w_meas',  [3 1], 'rad/s', 'Measured body rate = w_true + bias + noise'
        'b_true',  [3 1], 'rad/s', 'True gyro bias (simulation truth, for MEKF assessment only)'
        });

    buses.BUS_StarTrackerMeas = mkBus( ...
        'Star tracker output, Ts_st. Boresight +z (roll about z is 6x noisier).', { ...
        'q_meas',  [4 1], '1',     'Measured attitude quaternion B rel. I, scalar first, qs >= 0'
        't_meas',  1    , 's',     'Simulation time tag of q_meas'
        'valid',   1    , '',      'true when q_meas is usable (always true until a failure/blinding model exists)'
        });

    % --- Flight software -------------------------------------------------------
    buses.BUS_GuidanceRef = mkBus( ...
        'Attitude reference from Guidance (hold, eigen-axis slew, hold), Ts_fsw.', { ...
        'q_ref',    [4 1], '1',       'Reference attitude quaternion B rel. I, scalar first'
        'w_ref',    [3 1], 'rad/s',   'Reference body rate'
        'wdot_ref', [3 1], 'rad/s^2', 'Reference body angular acceleration (torque feedforward)'
        });

    buses.BUS_NavEstimate = mkBus( ...
        'MEKF attitude and gyro-bias estimate, Ts_fsw.', { ...
        'q_est',   [4 1], '1',     'Estimated attitude quaternion B rel. I, scalar first'
        'b_est',   [3 1], 'rad/s', 'Estimated gyro bias'
        'sig_att', [3 1], 'rad',   '1-sigma attitude uncertainty per body axis, sqrt(diag(P(1:3,1:3)))'
        'resid',   [3 1], 'rad',   'Last star tracker residual z = 2*vec(q_est^-1 (x) q_meas)'
        });

    buses.BUS_ControlCmd = mkBus( ...
        'Controller output, Ts_fsw; held (ZOH) by the continuous Plant.', { ...
        'u_cmd',   [3 1], 'N*m',   'Commanded torque on the body, saturated to +/- ctrl.u_max'
        'u_unsat', [3 1], 'N*m',   'Torque requested by the PD law before saturation'
        'sat',     [3 1], '',      'true per axis when |u_unsat| > ctrl.u_max (u_cmd is clamped)'
        });

    % --- Summary ---------------------------------------------------------------
    names = fieldnames(buses);
    fprintf('\n%-22s %-10s %-8s %-7s %-9s %s\n', 'Bus', 'Element', 'Type', 'Dims', 'Unit', 'Description');
    for i = 1:numel(names)
        b = buses.(names{i});
        for k = 1:numel(b.Elements)
            e = b.Elements(k);
            fprintf('%-22s %-10s %-8s %-7s %-9s %s\n', names{i}, e.Name, e.DataType, ...
                mat2str(e.Dimensions), e.Unit, e.Description);
        end
    end

    if ~p.Results.Apply
        fprintf('\nDry run: nothing written. Use defineCubeSatBuses(''Apply'', true) to store them.\n');
        return
    end

    % --- Store in the data dictionary (Design Data) ------------------------------
    dd  = Simulink.data.dictionary.open(p.Results.Dictionary);
    sec = getSection(dd, 'Design Data');
    for i = 1:numel(names)
        if exist(sec, names{i})
            setValue(getEntry(sec, names{i}), buses.(names{i}));
            fprintf('Updated %s\n', names{i});
        else
            addEntry(sec, names{i}, buses.(names{i}));
            fprintf('Added   %s\n', names{i});
        end
    end
    saveChanges(dd);
    fprintf('Saved %s\n', p.Results.Dictionary);
end

function bus = mkBus(description, rows)
%MKBUS Build a Simulink.Bus from {name, dims, unit, description} rows.
    bus = Simulink.Bus;
    bus.Description = description;
    bus.DataScope   = 'Auto';    % typedef emitted in cubesat_adcs_types.h
    els = Simulink.BusElement.empty;
    for k = 1:size(rows, 1)
        e = Simulink.BusElement;
        e.Name          = rows{k, 1};
        if isempty(rows{k, 3})
            e.DataType  = 'boolean';   % flags: no unit
        else
            e.DataType  = 'double';
        end
        e.Dimensions    = rows{k, 2};
        e.DimensionsMode = 'Fixed';
        e.Complexity    = 'real';
        e.Unit          = rows{k, 3};
        e.Description   = rows{k, 4};
        els(end + 1)    = e; %#ok<AGROW>
    end
    bus.Elements = els;
end
