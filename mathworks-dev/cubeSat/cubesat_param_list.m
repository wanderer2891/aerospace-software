%% cubesat_param_list.m
% Every parameter of cubesat_adcs, one per line, with meaning and units.
%
% WHERE THE VALUES REALLY LIVE
%   The .mdl does NOT hold the numbers. It holds only the NAMES (sc, gyro,
%   Ts_fsw, ...). The numbers are in the data dictionary
%   cubesat_adcs_data.sldd, linked by this line of cubesat_adcs.mdl:
%       <P Name="DataDictionary">cubesat_adcs_data.sldd</P>
%   The dictionary is filled by setupCubeSat.m from cubesat_params.m.
%
%   Running this script only creates variables in the base workspace, for
%   reading and checking. The model ignores them (base workspace access is
%   off in the dictionary). To CHANGE a value for real, edit
%   cubesat_params.m and run   setupCubeSat   (never with 'Rebuild', true).
%
%   The last section compares every value below with the dictionary.
%
%   Each entry says:  Used in = the block and where in the .mdl the name
%   appears (block dialog field, or MATLAB Function "Parameter" data).
%
%   Conventions: quaternions are scalar first [qs; qx; qy; qz], Hamilton
%   product, body relative to inertial. Rates are body rates in rad/s.

clear sc wheel guid ctrl gyro st ekf

%% 1. Rates and simulation (top-level dictionary entries) ==================

Ts_fsw = 0.1;    % s, flight software and gyro period (10 Hz).
                 % Used in: Sample time of Clock_fsw, Noise_gyro_v,
                 % Noise_gyro_u (block dialogs) and of the MATLAB Function
                 % blocks Gyro, Guidance, MEKF, Controller (chart property).

Ts_st  = 0.2;    % s, star tracker period (5 Hz).
                 % Used in: Sample time of Clock_st, Noise_st (dialogs) and
                 % of the StarTracker MATLAB Function block.

sim_dt = 0.05;   % s, fixed solver step (ode4).
                 % Used in: main_cfg > Solver > Fixed-step size. Copied as
                 % the text '0.05' when main_cfg is built, NOT linked by name.

sim_tf = 600;    % s, simulation stop time.
                 % Used in: main_cfg > Solver > Stop time. Copied as '600',
                 % NOT linked by name.

%% 2. Spacecraft: sc (3U CubeSat, 4 kg, uniform box 10 x 10 x 34 cm) ========
%   Used in: PlantDyn (J, T_dist), Controller (J), and the Initial
%   condition fields of Int_q, Int_w, Int_h (block dialogs).

m_sc = 4;  a_sc = 0.10;  b_sc = 0.10;  c_sc = 0.34;   % kg, m (helpers only)
sc.J      = diag([m_sc/12*(b_sc^2 + c_sc^2), ...
                  m_sc/12*(a_sc^2 + c_sc^2), ...
                  m_sc/12*(a_sc^2 + b_sc^2)]);
                  % kg m^2, inertia matrix = diag([0.041867 0.041867 0.006667])
sc.q0     = [1; 0; 0; 0];                % -, initial attitude (identity).
                                         %    Int_q > Initial condition
sc.w0     = deg2rad([0.5; -0.3; 0.2]);   % rad/s, initial body rate
                                         %    = [8.727e-3; -5.236e-3; 3.491e-3]
                                         %    Int_w > Initial condition
sc.T_dist = [1e-7; -2e-7; 1.5e-7];       % N m, constant disturbance torque
sc.h0     = zeros(3, 1);                 % N m s, initial wheel momentum.
                                         %    Int_h > Initial condition

%% 3. Reaction wheels: wheel (3 wheels along the body axes) =================
%   Not referenced by any block. u_max is copied into ctrl.u_max, and h_max
%   is used only by plotCubeSatResults.m.

wheel.u_max = 2e-3 * ones(3, 1);   % N m, max torque per wheel
wheel.h_max = 20e-3;               % N m s, momentum capacity (plot line only;
                                   %   the model does not saturate h)

%% 4. Guidance: guid (hold, one smooth eigen-axis slew, hold) ===============
%   Used in: Guidance MATLAB Function block, data "guid" (Parameter scope).

guid.q0     = [1; 0; 0; 0];                % -, reference attitude before the slew
guid.t_slew = 100;                         % s, slew start time
guid.T_slew = 150;                         % s, slew duration (ends at 250 s)
guid.angle  = deg2rad(45);                 % rad, slew angle = 0.785398
guid.axis   = [1; 2; 3] / norm([1; 2; 3]); % -, unit slew axis, body frame
                                           %    = [0.267261; 0.534522; 0.801784]

%% 5. Controller: ctrl (quaternion PD + gyroscopic compensation) ============
%   Used in: Controller MATLAB Function block, data "ctrl" (Parameter).
%   Design: per axis, Kp = 2*J*wn^2 and Kd = 2*zeta*wn*J, with:
wn_ctrl   = 0.2;   % rad/s, closed-loop natural frequency (helper only)
zeta_ctrl = 0.8;   % -, damping ratio (helper only)

ctrl.Kp    = 2 * diag(sc.J) * wn_ctrl^2;
             % N m (per unit quaternion error) = [3.3493e-3; 3.3493e-3; 5.3333e-4]
ctrl.Kd    = 2 * zeta_ctrl * wn_ctrl * diag(sc.J);
             % N m s/rad = [1.33973e-2; 1.33973e-2; 2.13333e-3]
ctrl.u_max = wheel.u_max;
             % N m, command saturation per axis = [2e-3; 2e-3; 2e-3]

%% 6. Gyro: gyro (Farrenkopf model: white noise + bias random walk) ========
%   Used in: Gyro MATLAB Function block, data "gyro" (Parameter).

gyro.Ts      = Ts_fsw;                       % s, gyro sample period = 0.1
gyro.sigma_v = deg2rad(0.15) / 60;           % rad/sqrt(s), angle random walk
                                             %   (0.15 deg/sqrt(h)) = 4.3633e-5
gyro.sigma_u = 3e-6;                         % rad/s^(3/2), rate random walk
                                             %   (drives the bias drift)
gyro.b0      = deg2rad([0.05; -0.03; 0.04]); % rad/s, initial TRUE bias
                                             %   = [8.727e-4; -5.236e-4; 6.981e-4]

%% 7. Star tracker: st (boresight along +z) =================================
%   Used in: StarTracker MATLAB Function block, data "st" (Parameter).

arcsec = pi / (180 * 3600);       % rad per arcsecond (helper only)
st.Ts    = Ts_st;                 % s, sample period = 0.2. Not read by the
                                  %   block code (its sample time is Ts_st).
st.sigma = [10; 10; 60] * arcsec; % rad, 1-sigma noise about x, y, z
                                  %   = [4.8481e-5; 4.8481e-5; 2.9089e-4]

%% 8. MEKF: ekf (estimates attitude and gyro bias) ==========================
%   Used in: MEKF MATLAB Function block, data "ekf" (Parameter), which
%   passes it to mekf_update.m (sigma_st) and mekf_propagate.m (Ts,
%   sigma_v, sigma_u).

ekf.Ts       = Ts_fsw;          % s, filter step = 0.1
ekf.sigma_v  = gyro.sigma_v;    % rad/sqrt(s), assumed gyro ARW (tuning)
ekf.sigma_u  = gyro.sigma_u;    % rad/s^(3/2), assumed gyro RRW (tuning)
ekf.sigma_st = st.sigma;        % rad, assumed star tracker noise (tuning)
ekf.q0       = [0.99996192306417131; 0.0050382676190790163; ...
               -0.0050382676190790163; 0.0050382676190790163];
                % -, initial estimate: truth rotated 1 deg about [1;-1;1]/sqrt(3)
                %   = qmult(sc.q0, qfromrotvec(deg2rad(1)*[1;-1;1]/sqrt(3)))
ekf.b0       = zeros(3, 1);     % rad/s, initial bias estimate
ekf.P0       = blkdiag(deg2rad(2)^2 * eye(3), deg2rad(0.1)^2 * eye(3));
                % 6x6 initial covariance of [dtheta (rad); db (rad/s)]:
                %   2 deg 1-sigma per axis on attitude -> 1.21847e-3 rad^2
                %   0.1 deg/s 1-sigma per axis on bias -> 3.04617e-6 (rad/s)^2

%% 9. Values typed directly in block dialogs (NOT in the dictionary) =======
%   These are literals inside cubesat_adcs.mdl itself. Listed here for
%   completeness; this script does not need them as variables.
%
%   Block (subsystem)            Field     Value          Meaning
%   Noise_gyro_v (Sensors)       Seed      [101;102;103]  gyro white noise
%   Noise_gyro_u (Sensors)       Seed      [104;105;106]  gyro bias walk noise
%   Noise_st     (Sensors)       Seed      [201;202;203]  star tracker noise
%   all three Random Number      Mean      zeros(3,1)     unit noise ...
%                                Variance  ones(3,1)      ... scaled in code
%
%   Constants written inside MATLAB Function code:
%   PlantDyn : 0.5 * (1 - |q|^2) * q   gain 0.5, pulls |q_raw| back to 1
%   MEKF     : t_meas > t_last + 1e-9  s, "new star tracker sample" tolerance
%   MEKF     : t_last = -1             s, so the first sample is always used

%% 10. Check: compare every value above with the data dictionary ===========
ddFile = 'cubesat_adcs_data.sldd';
if exist(ddFile, 'file')
    dd   = Simulink.data.dictionary.open(ddFile);
    dsec = getSection(dd, 'Design Data');
    names = {'Ts_fsw','Ts_st','sim_dt','sim_tf', ...
             'sc','wheel','guid','ctrl','gyro','st','ekf'};
    nBad = 0;
    for k = 1:numel(names)
        ddVal = getValue(getEntry(dsec, names{k}));
        myVal = eval(names{k});
        if ~localSame(myVal, ddVal)
            fprintf('  DIFFERS from dictionary: %s\n', names{k});
            nBad = nBad + 1;
        end
    end
    fprintf('Checked %d entries against %s: %d differ.\n', ...
            numel(names), ddFile, nBad);
    close(dd);
else
    fprintf('%s not on the path, comparison skipped.\n', ddFile);
end
clear m_sc a_sc b_sc c_sc wn_ctrl zeta_ctrl arcsec ddFile dd dsec names nBad k ddVal myVal

function same = localSame(a, b)
%   Equal within 1e-12 relative, field by field for structs.
    if isstruct(a) && isstruct(b)
        fa = sort(fieldnames(a));  fb = sort(fieldnames(b));
        same = isequal(fa, fb);
        for i = 1:numel(fa)
            if ~same, return; end
            same = localSame(a.(fa{i}), b.(fa{i}));
        end
    else
        same = isequal(size(a), size(b)) && ...
               all(abs(a(:) - b(:)) <= 1e-12 * max(1, abs(b(:))));
    end
end
