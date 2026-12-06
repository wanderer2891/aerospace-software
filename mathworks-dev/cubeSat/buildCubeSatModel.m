function buildCubeSatModel(mdl, mdlFile, ddName)
%BUILDCUBESATMODEL Build cubesat_adcs from scratch with add_block/add_line.
%   Called by setupCubeSat. Any existing model of the same name is closed
%   without saving and replaced.
%
%   Top level after the build:
%     Plant   rigid-body dynamics, quaternion kinematics, reaction wheels
%     Sensors gyro (bias + noise) and star tracker (noisy quaternion)
%     FSW     guidance, MEKF (calls mekf_propagate.m / mekf_update.m), controller

    if bdIsLoaded(mdl)
        close_system(mdl, 0);
    end
    if isfile(mdlFile)
        delete(mdlFile);
    end
    new_system(mdl);
    set_param(mdl, 'DataDictionary', ddName);

    ML = 'simulink/User-Defined Functions/MATLAB Function';
    m  = @(b) [mdl '/' b];

    % ===================== Plant (continuous) ============================
    addMLFcn(m('PlantDyn'), plantCode(), {'sc'}, '-1', [400 300 560 420], ...
        {'q_dot', 4; 'w_dot', 3; 'h_dot', 3});
    % q_true is computed in its own block from the integrator state only.
    % If PlantDyn computed it, q_true would depend directly on u_cmd and
    % close an algebraic loop through StarTracker -> MEKF -> Controller.
    addMLFcn(m('QNorm'), qnormCode(), {}, '-1', [750 290 830 320], {'q_true', 4});
    add_block('simulink/Continuous/Integrator', m('Int_q'), ...
        'InitialCondition', 'sc.q0', 'Position', [650 290 680 320]);
    add_block('simulink/Continuous/Integrator', m('Int_w'), ...
        'InitialCondition', 'sc.w0', 'Position', [650 340 680 370]);
    add_block('simulink/Continuous/Integrator', m('Int_h'), ...
        'InitialCondition', 'sc.h0', 'Position', [650 390 680 420]);

    % ===================== Sensors =======================================
    addMLFcn(m('Gyro'), gyroCode(), {'gyro'}, 'Ts_fsw', [850 100 990 180], ...
        {'w_meas', 3; 'b_true', 3});
    addNoise(m('Noise_gyro_v'), '[101;102;103]', 'Ts_fsw', [750 120 780 150]);
    addNoise(m('Noise_gyro_u'), '[104;105;106]', 'Ts_fsw', [750 160 780 190]);

    addMLFcn(m('StarTracker'), starTrackerCode(), {'st'}, 'Ts_st', [850 220 990 300], ...
        {'q_meas', 4; 't_meas', 1});
    addNoise(m('Noise_st'), '[201;202;203]', 'Ts_st', [750 240 780 270]);
    add_block('simulink/Sources/Digital Clock', m('Clock_st'), ...
        'SampleTime', 'Ts_st', 'Position', [740 280 790 300]);

    % ===================== Flight software ===============================
    add_block('simulink/Sources/Digital Clock', m('Clock_fsw'), ...
        'SampleTime', 'Ts_fsw', 'Position', [40 520 90 540]);
    addMLFcn(m('Guidance'), guidanceCode(), {'guid'}, 'Ts_fsw', [150 490 290 570], ...
        {'q_ref', 4; 'w_ref', 3; 'wdot_ref', 3});
    addMLFcn(m('MEKF'), mekfCode(), {'ekf'}, 'Ts_fsw', [150 150 310 260], ...
        {'q_est', 4; 'b_est', 3; 'sig_att', 3; 'resid', 3});
    addMLFcn(m('Controller'), controllerCode(), {'ctrl', 'sc'}, 'Ts_fsw', [400 450 560 600], ...
        {'u_cmd', 3});

    % ===================== Wiring ========================================
    % Plant
    L = @(src, dst) add_line(mdl, src, dst, 'autorouting', 'smart');
    L('PlantDyn/1', 'Int_q/1');
    L('PlantDyn/2', 'Int_w/1');
    L('PlantDyn/3', 'Int_h/1');
    L('Int_q/1', 'PlantDyn/1');
    L('Int_w/1', 'PlantDyn/2');
    L('Int_h/1', 'PlantDyn/3');
    L('Controller/1', 'PlantDyn/4');
    % Sensors
    L('Int_w/1', 'Gyro/1');
    L('Noise_gyro_v/1', 'Gyro/2');
    L('Noise_gyro_u/1', 'Gyro/3');
    L('Int_q/1', 'QNorm/1');
    L('QNorm/1', 'StarTracker/1');
    L('Noise_st/1', 'StarTracker/2');
    L('Clock_st/1', 'StarTracker/3');
    % FSW
    L('Clock_fsw/1', 'Guidance/1');
    L('Gyro/1', 'MEKF/1');
    L('StarTracker/1', 'MEKF/2');
    L('StarTracker/2', 'MEKF/3');
    L('MEKF/1', 'Controller/1');
    L('MEKF/2', 'Controller/2');
    L('Gyro/1', 'Controller/3');
    L('Int_h/1', 'Controller/4');
    L('Guidance/1', 'Controller/5');
    L('Guidance/2', 'Controller/6');
    L('Guidance/3', 'Controller/7');

    % ===================== Signal names and logging ======================
    logSig(m('QNorm'),       1, 'q_true');
    logSig(m('Int_w'),       1, 'w_true');
    logSig(m('Int_h'),       1, 'h_wheel');
    logSig(m('Gyro'),        1, 'w_meas');
    logSig(m('Gyro'),        2, 'b_true');
    logSig(m('StarTracker'), 1, 'q_meas');
    nameSig(m('StarTracker'),2, 't_meas');
    logSig(m('Guidance'),    1, 'q_ref');
    nameSig(m('Guidance'),   2, 'w_ref');
    nameSig(m('Guidance'),   3, 'wdot_ref');
    logSig(m('MEKF'),        1, 'q_est');
    logSig(m('MEKF'),        2, 'b_est');
    logSig(m('MEKF'),        3, 'sig_att');
    logSig(m('MEKF'),        4, 'resid');
    logSig(m('Controller'),  1, 'u_cmd');
    nameSig(m('PlantDyn'),   1, 'q_dot');
    nameSig(m('PlantDyn'),   2, 'w_dot');
    nameSig(m('PlantDyn'),   3, 'h_dot');
    nameSig(m('Int_q'),      1, 'q_raw');

    % ===================== Group into subsystems =========================
    try
        group(mdl, {'PlantDyn', 'Int_q', 'Int_w', 'Int_h', 'QNorm'}, 'Plant');
        group(mdl, {'Gyro', 'Noise_gyro_v', 'Noise_gyro_u', 'Term_b_true', ...
                    'StarTracker', 'Noise_st', 'Clock_st'}, 'Sensors');
        group(mdl, {'Clock_fsw', 'Guidance', 'MEKF', 'Controller', ...
                    'Term_sig_att', 'Term_resid'}, 'FSW');
    catch err
        warning('cubesat:group', ...
            'Could not group blocks into subsystems, the model stays flat: %s', err.message);
    end
    tidy(mdl);

    save_system(mdl, mdlFile);
    fprintf('  Built %s\n', mdlFile);
end

% =========================================================================
function addMLFcn(blk, code, params, Ts, pos, outs)
%   outs: {name, rows; ...}. Output sizes are set explicitly as column
%   vectors, otherwise Simulink cannot resolve them around the closed loop.
    add_block('simulink/User-Defined Functions/MATLAB Function', blk, 'Position', pos);
    rt = sfroot;
    ch = rt.find('-isa', 'Stateflow.EMChart', 'Path', blk);
    ch.Script = code;
    for k = 1:numel(params)
        d = ch.find('-isa', 'Stateflow.Data', 'Name', params{k});
        d.Scope   = 'Parameter';
        d.Tunable = false;
    end
    for k = 1:size(outs, 1)
        d = ch.find('-isa', 'Stateflow.Data', 'Name', outs{k,1}, 'Scope', 'Output');
        d.Props.Array.Size = sprintf('[%d 1]', outs{k,2});
        d.DataType = 'double';
    end
    % A MATLAB Function block ignores SampleTime unless its update method
    % is DISCRETE. Blocks with persistent state (Gyro, MEKF, ...) must be
    % discrete; the continuous plant blocks keep INHERITED with '-1'.
    if strcmp(Ts, '-1')
        ch.ChartUpdate = 'INHERITED';
    else
        ch.ChartUpdate = 'DISCRETE';
        ch.SampleTime  = Ts;
    end
end

function addNoise(blk, seed, Ts, pos)
%   Unit-variance white noise, 3x1. Scaling happens in the sensor functions.
    add_block('simulink/Sources/Random Number', blk, ...
        'Mean', 'zeros(3,1)', 'Variance', 'ones(3,1)', 'Seed', seed, ...
        'SampleTime', Ts, 'Position', pos);
end

function nameSig(blk, port, name)
%   Names the line leaving an output port. An output that feeds nothing
%   (logged only, such as b_true) first gets a Terminator, Term_<name>.
    ph = get_param(blk, 'PortHandles');
    ln = get_param(ph.Outport(port), 'Line');
    if ln == -1
        parent = get_param(blk, 'Parent');
        pos    = get_param(blk, 'Position');
        tb     = [parent '/Term_' name];
        add_block('simulink/Sinks/Terminator', tb, ...
            'Position', [pos(3)+60, pos(2)+20*port, pos(3)+80, pos(2)+20*port+20]);
        add_line(parent, [get_param(blk, 'Name') '/' num2str(port)], ...
                 ['Term_' name '/1'], 'autorouting', 'smart');
        ln = get_param(ph.Outport(port), 'Line');
    end
    set_param(ln, 'Name', name);
end

function logSig(blk, port, name)
    nameSig(blk, port, name);
    ph = get_param(blk, 'PortHandles');
    set_param(ph.Outport(port), 'DataLogging', 'on');
end

function group(mdl, names, subName)
    bh = zeros(1, numel(names));
    for k = 1:numel(names)
        bh(k) = get_param([mdl '/' names{k}], 'Handle');
    end
    Simulink.BlockDiagram.createSubsystem(bh, 'Name', subName);
end

function tidy(mdl)
    try
        Simulink.BlockDiagram.arrangeSystem(mdl);
        subs = find_system(mdl, 'SearchDepth', 1, 'BlockType', 'SubSystem');
        for k = 1:numel(subs)
            if strcmp(get_param(subs{k}, 'SFBlockType'), 'NONE')
                Simulink.BlockDiagram.arrangeSystem(subs{k});
            end
        end
    catch
        % layout only, not essential
    end
end

% =========================================================================
%  MATLAB Function block code
% =========================================================================
function c = plantCode()
c = strjoin({
'function [q_dot, w_dot, h_dot] = PlantDyn(q_raw, w, h, u_cmd, sc)'
'%PLANTDYN Rigid body with 3 reaction wheels along the body axes.'
'%   J*w_dot = -w x (J*w + h) + u + T_dist,   h_dot = -u'
'%   q_dot = 0.5 * q (x) [0; w], plus a term that keeps |q| = 1.'
'q_raw = q_raw(:);  w = w(:);  h = h(:);  u = u_cmd(:);'
'q_dot  = 0.5 * qmult(q_raw, [0; w]) + 0.5 * (1 - q_raw.''*q_raw) * q_raw;'
'w_dot  = sc.J \ (-cross(w, sc.J*w + h) + u + sc.T_dist);'
'h_dot  = -u;'
}, newline);
end

function c = qnormCode()
c = strjoin({
'function q_true = QNorm(q_raw)'
'%QNORM Unit attitude quaternion from the integrator state.'
'q_true = q_raw(:) / norm(q_raw);'
}, newline);
end

function c = gyroCode()
c = strjoin({
'function [w_meas, b_true] = Gyro(w_true, n_v, n_u, gyro)'
'%GYRO 3-axis rate gyro: w_meas = w + b + ARW noise, b follows a random walk.'
'persistent b'
'if isempty(b)'
'    b = gyro.b0(:);'
'end'
'b_true = b;'
'w_meas = w_true(:) + b + gyro.sigma_v / sqrt(gyro.Ts) * n_v(:);'
'b = b + gyro.sigma_u * sqrt(gyro.Ts) * n_u(:);'
}, newline);
end

function c = starTrackerCode()
c = strjoin({
'function [q_meas, t_meas] = StarTracker(q_true, n, t, st)'
'%STARTRACKER Noisy attitude quaternion, error is a small body-frame rotation.'
'q_meas = qmult(q_true(:), qfromrotvec(st.sigma(:) .* n(:)));'
'q_meas = q_meas / norm(q_meas);'
'if q_meas(1) < 0'
'    q_meas = -q_meas;'
'end'
't_meas = t;   % time tag, the MEKF uses it to detect a new measurement'
}, newline);
end

function c = guidanceCode()
c = strjoin({
'function [q_ref, w_ref, wdot_ref] = Guidance(t, guid)'
'%GUIDANCE Hold guid.q0, then a smooth (1-cos) eigen-axis slew, then hold.'
'tau  = min(max((t - guid.t_slew) / guid.T_slew, 0), 1);'
'ang  = guid.angle * (1 - cos(pi*tau)) / 2;'
'rate = 0;  acc = 0;'
'if t >= guid.t_slew && t <= guid.t_slew + guid.T_slew'
'    rate = guid.angle * pi   / (2*guid.T_slew)   * sin(pi*tau);'
'    acc  = guid.angle * pi^2 / (2*guid.T_slew^2) * cos(pi*tau);'
'end'
'q_ref    = qmult(guid.q0(:), qfromrotvec(guid.axis(:) * ang));'
'w_ref    = guid.axis(:) * rate;'
'wdot_ref = guid.axis(:) * acc;'
}, newline);
end

function c = mekfCode()
c = strjoin({
'function [q_est, b_est, sig_att, resid] = MEKF(w_meas, q_meas, t_meas, ekf)'
'%MEKF Multiplicative EKF on attitude and gyro bias.'
'%   The filter itself is in mekf_propagate.m and mekf_update.m; this block'
'%   only holds the filter state between steps.'
'%   Each step: update with the star tracker if a new sample arrived, output'
'%   the estimate at this time, then propagate to the next step with the gyro.'
'persistent q b P t_last z'
'if isempty(q)'
'    q = ekf.q0(:);  b = ekf.b0(:);  P = ekf.P0;'
'    t_last = -1;    z = zeros(3, 1);'
'end'
'if t_meas > t_last + 1e-9'
'    [q, b, P, z] = mekf_update(q, b, P, q_meas(:), ekf);'
'    t_last = t_meas;'
'end'
'q_est   = q;'
'b_est   = b;'
'sig_att = sqrt(diag(P(1:3, 1:3)));'
'resid   = z;'
'[q, b, P] = mekf_propagate(q, b, P, w_meas(:), ekf);'
}, newline);
end

function c = controllerCode()
c = strjoin({
'function u_cmd = Controller(q_est, b_est, w_meas, h, q_ref, w_ref, wdot_ref, ctrl, sc)'
'%CONTROLLER Quaternion feedback PD with gyroscopic compensation and'
'%   reference acceleration feedforward. u_cmd is the torque on the body.'
'w  = w_meas(:) - b_est(:);'
'qe = qmult(qconj(q_ref), q_est);'
'if qe(1) < 0'
'    qe = -qe;'
'end'
'we = w - w_ref(:);'
'u  = -ctrl.Kp .* qe(2:4) - ctrl.Kd .* we ...'
'     + cross(w, sc.J*w + h(:)) + sc.J * wdot_ref(:);'
'u_cmd = min(max(u, -ctrl.u_max), ctrl.u_max);'
}, newline);
end
