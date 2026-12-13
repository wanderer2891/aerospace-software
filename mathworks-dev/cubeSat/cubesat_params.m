function P = cubesat_params()
%CUBESAT_PARAMS Parameters of the CubeSat attitude simulation.
%   Every top-level field of P becomes one entry in the Design Data section
%   of cubesat_adcs_data.sldd (see cubeStatInitEverything.m). This file is the source
%   of truth: edit it here, then re-run cubeStatInitEverything.
%
%   Conventions used everywhere in the model and the FSW functions:
%     - Quaternions are scalar first, q = [qs; qx; qy; qz], Hamilton product.
%     - q is the attitude of the body frame relative to the inertial frame:
%       v_I = q (x) [0; v_B] (x) q*, and q_dot = 0.5 * q (x) [0; w_B].
%     - Rates w are body rates in rad/s.

    % --- Rates and simulation ---------------------------------------------
    P.Ts_fsw = 0.1;     % flight software and gyro rate, s (10 Hz)
    P.Ts_st  = 0.2;     % star tracker rate, s (5 Hz)
    P.sim_dt = 0.05;    % fixed solver step, s
    P.sim_tf = 600;     % stop time, s

    % --- Spacecraft: 3U CubeSat, 4 kg, uniform box 10 x 10 x 34 cm --------
    m = 4;  a = 0.10;  b = 0.10;  c = 0.34;
    sc.J      = diag([m/12*(b^2 + c^2), m/12*(a^2 + c^2), m/12*(a^2 + b^2)]); % kg m^2
    sc.q0     = [1; 0; 0; 0];                    % initial attitude
    sc.w0     = deg2rad([0.5; -0.3; 0.2]);       % initial body rate, rad/s
    sc.T_dist = [1e-7; -2e-7; 1.5e-7];           % constant disturbance torque, N m
    sc.h0     = zeros(3, 1);                     % initial wheel momentum, N m s
    P.sc = sc;

    % --- Reaction wheels (3 orthogonal wheels along body axes) -------------
    wheel.u_max = 2e-3 * ones(3, 1);  % max wheel torque, N m
    wheel.h_max = 20e-3;              % momentum capacity, N m s (for plots only)
    P.wheel = wheel;

    % --- Guidance: hold, then a smooth eigen-axis slew, then hold ----------
    guid.q0      = sc.q0;                       % reference before the slew
    guid.t_slew  = 100;                         % slew start, s
    guid.T_slew  = 150;                         % slew duration, s
    guid.angle   = deg2rad(45);                 % slew angle, rad
    guid.axis    = [1; 2; 3] / norm([1; 2; 3]); % slew axis, body frame
    P.guid = guid;

    % --- Controller: quaternion feedback PD + gyroscopic compensation ------
    %   Small angles: J*th_dd = -Kp*th/2 - Kd*th_d, so Kp = 2*J*wn^2, Kd = 2*zeta*wn*J
    wn = 0.2;  zeta = 0.8;
    Jd = diag(sc.J);
    ctrl.Kp    = 2 * Jd * wn^2;
    ctrl.Kd    = 2 * zeta * wn * Jd;
    ctrl.u_max = wheel.u_max;
    P.ctrl = ctrl;

    % --- Gyro: rate noise (ARW) and bias random walk (RRW) -----------------
    gyro.Ts      = P.Ts_fsw;
    gyro.sigma_v = deg2rad(0.15) / 60;           % ARW, 0.15 deg/sqrt(h) -> rad/sqrt(s)
    gyro.sigma_u = 3e-6;                         % RRW, rad/s^(3/2)
    gyro.b0      = deg2rad([0.05; -0.03; 0.04]); % initial true bias, rad/s
    P.gyro = gyro;

    % --- Star tracker: noise per body axis (boresight along +z) ------------
    arcsec   = pi / (180 * 3600);
    st.Ts    = P.Ts_st;
    st.sigma = [10; 10; 60] * arcsec;            % 1-sigma, rad
    P.st = st;

    % --- MEKF: estimates attitude and gyro bias ----------------------------
    ekf.Ts       = P.Ts_fsw;
    ekf.sigma_v  = gyro.sigma_v;                 % tuning, matched to the gyro model
    ekf.sigma_u  = gyro.sigma_u;
    ekf.sigma_st = st.sigma;
    errAxis      = [1; -1; 1] / sqrt(3);
    ekf.q0       = qmult(sc.q0, qfromrotvec(deg2rad(1) * errAxis)); % 1 deg initial error
    ekf.b0       = zeros(3, 1);
    ekf.P0       = blkdiag(deg2rad(2)^2 * eye(3), deg2rad(0.1)^2 * eye(3));
    P.ekf = ekf;

    % --- Orbit: two-body + J2, ECI = the inertial frame I of the attitude --
    %   Circular 500 km, 97.4 deg (sun-synchronous with J2), same defaults as
    %   plotCubeSatOrbit. Greenwich is on X_I at t = 0 (era0 = 0).
    orb.mu    = 3.986004418e14;     % Earth gravitational parameter, m^3/s^2
    orb.R_E   = 6378137;            % Earth equatorial radius, m
    orb.J2    = 1.08262668e-3;      % Earth oblateness, -
    orb.w_E   = 7.2921159e-5;       % Earth rotation rate, rad/s
    orb.era0  = 0;                  % Earth rotation angle at t = 0, rad
    orb.alt0  = 500e3;              % initial altitude (circular orbit), m
    orb.inc   = deg2rad(97.4);      % inclination, rad
    orb.raan  = 0;                  % right ascension of ascending node, rad
    orb.u0    = 0;                  % argument of latitude at t = 0, rad
    a  = orb.R_E + orb.alt0;
    Ci = [1 0 0; 0 cos(orb.inc) -sin(orb.inc); 0 sin(orb.inc) cos(orb.inc)];
    Co = [cos(orb.raan) -sin(orb.raan) 0; sin(orb.raan) cos(orb.raan) 0; 0 0 1];
    orb.r0 = Co * Ci * (a * [cos(orb.u0); sin(orb.u0); 0]);                  % m
    orb.v0 = Co * Ci * (sqrt(orb.mu / a) * [-sin(orb.u0); cos(orb.u0); 0]);  % m/s
    P.orb = orb;
end
