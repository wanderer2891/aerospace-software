function convertGyroToSubsystem(mdl)
%CONVERTGYROTOSUBSYSTEM Replace the Gyro MATLAB Function block by a pure
%   Simulink subsystem with the same ports, same parameters and the same
%   numbers, in place.
%
%   load_system('cubesat_adcs');      % or open it
%   convertGyroToSubsystem            % mdl defaults to 'cubesat_adcs'
%
%   The model is NOT saved. Look at it, run it, and then save it yourself.
%   To undo, close it without saving:  close_system('cubesat_adcs', 0)
%
%   What the new subsystem computes (same as the MATLAB code):
%       b_true = b                                   (Unit Delay output)
%       w_meas = (b + w_true) + sigma_v/sqrt(Ts) * n_v
%       b(next)= b + sigma_u*sqrt(Ts) * n_u           (Unit Delay input)
%   with b starting at gyro.b0. The first two terms are added first, like
%   in the MATLAB code, so the results match to the last bit.
%
%   Inside layout (no crossing lines):
%
%     n_u -> [RRW gain] -> (+)Sum_bias -> [Unit Delay b] --+--> b_true (top)
%                             ^ (feedback over the top) ---+
%                                                          v
%     w_true ------------------------------------------> (+)
%                                                          (+) Sum_meas -> w_meas
%     n_v  -> [ARW gain] --------------------------------> (+)
%
%   The subsystem is atomic with sample time Ts_fsw, like the old block,
%   so w_true is sampled every 0.1 s (Simulink inserts the rate
%   transition, as before).
%
%   Not carried over: the line from your annotation to the old block. The
%   annotation stays, only its connector is dropped. Reattach it by hand.

    if nargin < 1, mdl = 'cubesat_adcs'; end
    load_system(mdl);

    % --- 1. Find the old block ----------------------------------------------
    old = find_system(mdl, 'LookUnderMasks', 'all', 'FollowLinks', 'on', ...
                      'BlockType', 'SubSystem', 'Name', 'Gyro');
    if isempty(old), error('No block named Gyro in %s.', mdl); end
    old = old{1};
    if ~strcmp(get_param(old, 'SFBlockType'), 'MATLAB Function')
        error('%s is not a MATLAB Function block (already converted?).', old);
    end
    parent = get_param(old, 'Parent');
    pos    = get_param(old, 'Position');

    % --- 2. Remember its connections ----------------------------------------
    lh = get_param(old, 'LineHandles');
    nIn = numel(lh.Inport);  nOut = numel(lh.Outport);
    src = zeros(1, nIn);
    for k = 1:nIn
        src(k) = get_param(lh.Inport(k), 'SrcPortHandle');
    end
    dst = cell(1, nOut);  sigName = cell(1, nOut);  logOn = false(1, nOut);
    ph = get_param(old, 'PortHandles');
    for k = 1:nOut
        dst{k}     = get_param(lh.Outport(k), 'DstPortHandle');
        sigName{k} = get_param(lh.Outport(k), 'Name');
        logOn(k)   = strcmp(get_param(ph.Outport(k), 'DataLogging'), 'on');
    end

    % --- 3. Delete old block and its lines -----------------------------------
    % Input lines: delete only the segment into Gyro, so a source that also
    % feeds other blocks keeps its other branches.
    for k = 1:nIn
        sb = get_param(get_param(src(k), 'Parent'), 'Name');
        sp = get_param(src(k), 'PortNumber');
        delete_line(parent, sprintf('%s/%d', sb, sp), sprintf('Gyro/%d', k));
    end
    % Output lines start at Gyro, so the whole line goes.
    for k = 1:nOut
        delete_line(lh.Outport(k));
    end
    delete_block(old);

    % --- 4. New empty subsystem in the same place ----------------------------
    sys = [parent '/Gyro'];
    add_block('simulink/Ports & Subsystems/Subsystem', sys, 'Position', pos);
    Simulink.SubSystem.deleteContents(sys);
    set_param(sys, 'TreatAsAtomicUnit', 'on', 'SystemSampleTime', 'Ts_fsw');
    set_param(sys, 'Description', ...
        ['3-axis rate gyro, Farrenkopf model. w_meas = w_true + b + ARW noise, ' ...
         'b follows a random walk. Parameters from struct gyro.']);

    % --- 5. Contents ----------------------------------------------------------
    % Ports (port numbers follow the order they are added)
    add_block('simulink/Sources/In1',  [sys '/w_true'], 'Position', [ 40 113  70 127]);
    add_block('simulink/Sources/In1',  [sys '/n_v'],    'Position', [ 40 173  70 187]);
    add_block('simulink/Sources/In1',  [sys '/n_u'],    'Position', [ 40  63  70  77]);
    add_block('simulink/Sinks/Out1',   [sys '/w_meas'], 'Position', [640 113 670 127]);
    add_block('simulink/Sinks/Out1',   [sys '/b_true'], 'Position', [640   3 670  17]);

    % Bias random walk: b(next) = b + sigma_u*sqrt(Ts)*n_u
    add_block('simulink/Math Operations/Gain', [sys '/RRW'], ...
              'Gain', 'gyro.sigma_u*sqrt(gyro.Ts)', 'Position', [130 55 210 85]);
    add_block('simulink/Math Operations/Sum', [sys '/Sum_bias'], ...
              'Inputs', '++', 'IconShape', 'rectangular', 'Position', [300 40 330 80]);
    add_block('simulink/Discrete/Unit Delay', [sys '/b'], ...
              'InitialCondition', 'gyro.b0', 'Position', [370 42 410 78]);

    % Measurement: w_meas = (b + w_true) + sigma_v/sqrt(Ts)*n_v
    add_block('simulink/Math Operations/Gain', [sys '/ARW'], ...
              'Gain', 'gyro.sigma_v/sqrt(gyro.Ts)', 'Position', [300 165 380 195]);
    add_block('simulink/Math Operations/Sum', [sys '/Sum_meas'], ...
              'Inputs', '+++', 'IconShape', 'rectangular', 'Position', [520 30 550 210]);

    al = @(a, b) add_line(sys, a, b, 'autorouting', 'smart');
    al('n_u/1',      'RRW/1');
    al('RRW/1',      'Sum_bias/2');
    al('Sum_bias/1', 'b/1');
    al('b/1',        'Sum_meas/1');     % b first ...
    al('w_true/1',   'Sum_meas/2');     % ... then w_true: (b + w) + noise
    al('n_v/1',      'ARW/1');
    al('ARW/1',      'Sum_meas/3');
    al('Sum_meas/1', 'w_meas/1');
    al('b/1',        'b_true/1');       % branch up and right, over the top
    al('b/1',        'Sum_bias/1');     % feedback, over the top

    % Signal names inside
    nameLine(sys, 'b', 1, 'b');
    nameLine(sys, 'Sum_meas', 1, 'w_meas');

    % --- 6. Reconnect outside, restore names and logging ---------------------
    nph = get_param(sys, 'PortHandles');
    for k = 1:nIn
        add_line(parent, src(k), nph.Inport(k), 'autorouting', 'smart');
    end
    for k = 1:nOut
        for d = dst{k}(:).'
            add_line(parent, nph.Outport(k), d, 'autorouting', 'smart');
        end
        ln = get_param(nph.Outport(k), 'Line');
        if ~isempty(sigName{k}), set_param(ln, 'Name', sigName{k}); end
        if logOn(k), set_param(nph.Outport(k), 'DataLogging', 'on'); end
    end

    fprintf(['Gyro replaced by a Simulink subsystem in %s (not saved).\n' ...
             'Check it, then save_system(''%s''), or undo with ' ...
             'close_system(''%s'', 0).\n'], parent, mdl, mdl);
end

function nameLine(sys, blk, port, name)
    ph = get_param([sys '/' blk], 'PortHandles');
    set_param(get_param(ph.Outport(port), 'Line'), 'Name', name);
end
