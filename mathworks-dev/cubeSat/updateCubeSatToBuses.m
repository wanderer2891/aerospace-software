function updateCubeSatToBuses()
%UPDATECUBESATTOBUSES Replace the vector interfaces of cubesat_adcs with buses.
%
%   Prerequisite: defineCubeSatBuses('Apply', true)  (bus objects in the sldd)
%
%   Edits the LOADED model in place and does NOT save it. To undo everything:
%       close_system('cubesat_adcs', 0); load_system('cubesat_adcs');
%   When the result looks right: save_system('cubesat_adcs').
%   Start from the saved model (close without saving first), so that unsaved
%   debug blocks do not get in the way.
%
%   What changes (block names in brackets are new):
%
%   Plant    outputs w_true, q_true, h_wheel -> [BC_PlantState] -> Outport plantState
%            input u_cmd renamed ctrlCmd -> [BS_ctrlCmd] (u_cmd) -> existing Goto u_cmd
%   Sensors  inputs w_true, q_true -> one Inport plantState -> [BS_plantState] -> Gyro, StarTracker
%            Gyro w_meas, b_true -> [BC_GyroMeas] -> Outport gyroMeas (Term_b_true removed)
%            StarTracker q_meas, t_meas + [ST_valid] (true, Ts_st)
%                                  -> [BC_StarTrackerMeas] -> Outport stMeas
%   FSW      inputs gyroMeas, stMeas, h  -> [BS_gyroMeas], [BS_stMeas] -> existing Gotos
%            Guidance -> [BC_GuidanceRef] -> Goto ref;  From ref -> [BS_ref] -> Controller
%            MEKF     -> [BC_NavEstimate] -> Goto nav;  From nav -> [BS_nav] -> Controller
%            (Term_sig_att and Term_resid removed: sig_att and resid now live in the bus)
%            Controller code gets two more outputs, u_unsat and sat
%            Controller -> [BC_ControlCmd] -> Outport ctrlCmd
%   Top      Plant -> Goto plantState;  From plantState -> Sensors
%            From plantState -> [BS_h] (h_wheel) -> FSW h
%            Sensors gyroMeas, stMeas -> FSW;  FSW -> Goto ctrlCmd;  From ctrlCmd -> Plant
%
%   Every Bus Creator is nonvirtual, so each bus becomes one C struct in the
%   generated code, and its output is a named test point so it keeps its own
%   global storage (needed by the C API lookup in a later step).
%
%   Layout: new blocks are placed next to the ones they replace, with smart
%   autorouting. Expect to tidy a few lines by hand.

    mdl = 'cubesat_adcs';
    load_system(mdl);
    P = [mdl '/Plant'];  S = [mdl '/Sensors'];  F = [mdl '/FSW'];

    % --- Checks -----------------------------------------------------------------
    busNames = {'BUS_PlantState', 'BUS_GyroMeas', 'BUS_StarTrackerMeas', ...
                'BUS_GuidanceRef', 'BUS_NavEstimate', 'BUS_ControlCmd'};
    for k = 1:numel(busNames)
        if ~Simulink.data.existsInGlobal(mdl, busNames{k})
            error('%s not found. Run defineCubeSatBuses(''Apply'', true) first.', busNames{k});
        end
    end
    if getSimulinkBlockHandle([P '/BC_PlantState']) ~= -1
        error(['The model is already converted. To start over: ' ...
               'close_system(''%s'', 0); load_system(''%s'');'], mdl, mdl);
    end

    % --- Phase 0: trace the current wiring (nothing changes yet) -----------------
    T.plantGotos  = dstBlocks(P, 1:3);              % Goto w_true, q_true, h_wheel
    T.sensFrom    = srcBlock(S, 1:2);               % From w_true, From q_true
    T.fswFromH    = {srcBlock(F, 4)};               % From h_wheel
    T.fswGoto     = dstBlocks(F, 1);                % Goto u_cmd
    T.plantFrom   = {srcBlock(P, 1)};               % From u_cmd

    probeBlocks = { ...
        srcBlock([P '/q_true'], 1), srcBlock([P '/w_true'], 1), srcBlock([P '/h_wheel'], 1), ...
        [S '/Gyro'], [S '/StarTracker'], [F '/Guidance'], [F '/MEKF']};
    dims = probeDims(mdl, probeBlocks);

    % Top-level lines of the three subsystems go first: their ports are about
    % to change.
    for b = {P, S, F}
        deleteAllLines(b{1});
    end

    % --- Phase 1: Plant ----------------------------------------------------------
    srcs = struct( ...
        'blk',  {srcBlock([P '/q_true'], 1), srcBlock([P '/w_true'], 1), srcBlock([P '/h_wheel'], 1)}, ...
        'port', {srcPort([P '/q_true'], 1),  srcPort([P '/w_true'], 1),  srcPort([P '/h_wheel'], 1)}, ...
        'elem', {'q_true', 'w_true', 'h_wheel'});
    outPos = get_param([P '/q_true'], 'Position');
    removeBlocks({[P '/w_true'], [P '/q_true'], [P '/h_wheel']});
    busToOutport(P, 'BC_PlantState', 'BUS_PlantState', srcs, dims, 'plantState', outPos);

    insertBusSelector(P, 'u_cmd', 'ctrlCmd', 'BS_ctrlCmd', {'u_cmd'});

    % --- Phase 2: Sensors --------------------------------------------------------
    gyroDst = dstPorts([S '/w_true'], 1);            % Gyro in 1
    stDst   = dstPorts([S '/q_true'], 1);            % StarTracker in 1
    deleteAllLines([S '/w_true']);
    removeBlocks({[S '/q_true']});
    set_param([S '/w_true'], 'Name', 'plantState');
    bs = addBusSelector(S, 'BS_plantState', [S '/plantState'], {'w_true', 'q_true'});
    connect(S, bs, 1, gyroDst);
    connect(S, bs, 2, stDst);

    gyro = srcBlock([S '/w_meas'], 1);
    st   = srcBlock([S '/q_meas'], 1);
    gyroSrcs = struct('blk', {gyro, gyro}, 'port', {1, 2}, 'elem', {'w_meas', 'b_true'});
    gyroPos  = get_param([S '/w_meas'], 'Position');
    stPos    = get_param([S '/q_meas'], 'Position');
    removeBlocks({[S '/w_meas'], [S '/q_meas'], [S '/t_meas'], [S '/Term_b_true']});

    busToOutport(S, 'BC_GyroMeas', 'BUS_GyroMeas', gyroSrcs, dims, 'gyroMeas', gyroPos);

    stPorts = get_param(st, 'Position');
    add_block('simulink/Sources/Constant', [S '/ST_valid'], ...
        'Value', 'true', 'OutDataTypeStr', 'boolean', 'SampleTime', 'Ts_st', ...
        'Position', [stPorts(1), stPorts(4) + 30, stPorts(1) + 50, stPorts(4) + 55]);
    stSrcs = struct('blk', {st, st, [S '/ST_valid']}, 'port', {1, 2, 1}, ...
                    'elem', {'q_meas', 't_meas', 'valid'});
    busToOutport(S, 'BC_StarTrackerMeas', 'BUS_StarTrackerMeas', stSrcs, dims, 'stMeas', stPos);
    set_param([S '/stMeas'], 'Port', '2');

    % --- Phase 3: FSW ------------------------------------------------------------
    insertBusSelector(F, 'w_meas', 'gyroMeas', 'BS_gyroMeas', {'w_meas'});
    tDst = dstPorts([F '/t_meas'], 1);               % Goto t_meas
    removeBlocks({[F '/t_meas']});
    bsSt = insertBusSelector(F, 'q_meas', 'stMeas', 'BS_stMeas', {'q_meas', 't_meas'});
    connect(F, bsSt, 2, tDst);
    set_param([F '/gyroMeas'], 'Port', '1');
    set_param([F '/stMeas'],   'Port', '2');
    set_param([F '/h'],        'Port', '3');

    packToGoto(F, [F '/Guidance'], {'q_ref', 'w_ref', 'wdot_ref'}, ...
               'BC_GuidanceRef', 'BUS_GuidanceRef', 'ref', dims);
    unpackFromGoto(F, {'q_ref', 'w_ref', 'wdot_ref'}, 'ref', 'BS_ref');

    packToGoto(F, [F '/MEKF'], {'q_est', 'b_est', 'sig_att', 'resid'}, ...
               'BC_NavEstimate', 'BUS_NavEstimate', 'nav', dims);
    unpackFromGoto(F, {'q_est', 'b_est'}, 'nav', 'BS_nav');

    ctrl = [F '/Controller'];
    deleteLine(outLine(ctrl, 1));                    % old u_cmd line (inputs stay)
    addControllerOutputs(mdl, ctrl);
    ctrlSrcs = struct('blk', {ctrl, ctrl, ctrl}, 'port', {1, 2, 3}, ...
                      'elem', {'u_cmd', 'u_unsat', 'sat'});
    outPos = get_param([F '/u_cmd'], 'Position');
    removeBlocks({[F '/u_cmd']});
    busToOutport(F, 'BC_ControlCmd', 'BUS_ControlCmd', ctrlSrcs, dims, 'ctrlCmd', outPos);

    % --- Phase 4: top level ------------------------------------------------------
    gP = T.plantGotos;                               % {Goto w_true, Goto q_true, Goto h_wheel}
    set_param(gP{1}, 'GotoTag', 'plantState');
    removeBlocks(gP(2:end));
    nameLine(add_line(mdl, 'Plant/1', [bname(gP{1}) '/1'], 'autorouting', 'smart'), 'plantState');

    set_param(T.sensFrom{1}, 'GotoTag', 'plantState');
    removeBlocks(T.sensFrom(2:end));
    add_line(mdl, [bname(T.sensFrom{1}) '/1'], 'Sensors/1', 'autorouting', 'smart');

    nameLine(add_line(mdl, 'Sensors/1', 'FSW/1', 'autorouting', 'smart'), 'gyroMeas');
    nameLine(add_line(mdl, 'Sensors/2', 'FSW/2', 'autorouting', 'smart'), 'stMeas');

    fromH = T.fswFromH{1};
    set_param(fromH, 'GotoTag', 'plantState');
    bsH = addBusSelector(mdl, 'BS_h', fromH, {'h_wheel'});
    add_line(mdl, [bname(bsH) '/1'], 'FSW/3', 'autorouting', 'smart');   % Bus Selector outputs keep the element name (h_wheel)

    set_param(T.fswGoto{1}, 'GotoTag', 'ctrlCmd');
    nameLine(add_line(mdl, 'FSW/1', [bname(T.fswGoto{1}) '/1'], 'autorouting', 'smart'), 'ctrlCmd');
    set_param(T.plantFrom{1}, 'GotoTag', 'ctrlCmd');
    add_line(mdl, [bname(T.plantFrom{1}) '/1'], 'Plant/1', 'autorouting', 'smart');

    % --- Phase 5: check ----------------------------------------------------------
    fprintf('\nConverted %s (not saved). Updating the diagram...\n', mdl);
    try
        set_param(mdl, 'SimulationCommand', 'update');
        fprintf('Update diagram OK. Check the layout, then save_system(''%s'').\n', mdl);
    catch err
        fprintf(2, 'Update diagram failed:\n%s\n', err.getReport('basic'));
        fprintf(2, 'Send me the message above. Undo: close_system(''%s'', 0)\n', mdl);
    end
end

% =============================================================================
% Bus building blocks
% =============================================================================
function busToOutport(sys, bcName, busName, srcs, dims, outName, outPos)
% Nonvirtual Bus Creator fed by srcs (in bus element order) -> new Outport.
    bc = addBusCreator(sys, bcName, busName, srcs, dims, outPos);
    w = outPos(3) - outPos(1);  h = outPos(4) - outPos(2);
    bcPos = get_param(bc, 'Position');
    cy = (bcPos(2) + bcPos(4)) / 2;
    add_block('simulink/Sinks/Out1', [sys '/' outName], ...
        'Position', [bcPos(3) + 60, cy - h/2, bcPos(3) + 60 + w, cy + h/2]);
    l = add_line(sys, [bcName '/1'], [outName '/1'], 'autorouting', 'smart');
    nameLine(l, outName);
    markTestPoint(bc);
end

function bc = addBusCreator(sys, bcName, busName, srcs, dims, refPos)
    n = numel(srcs);
    x = refPos(1) - 120;  cy = (refPos(2) + refPos(4)) / 2;  h = max(40, 30 * n);
    bc = [sys '/' bcName];
    add_block('simulink/Signal Routing/Bus Creator', bc, ...
        'Inputs', num2str(n), 'Position', [x, cy - h/2, x + 8, cy + h/2]);
    set_param(bc, 'OutDataTypeStr', ['Bus: ' busName], 'NonVirtualBus', 'on');

    bus = Simulink.data.evalinGlobal(bdroot(sys), busName);
    for k = 1:n
        e   = bus.Elements(k);
        if ~strcmp(e.Name, srcs(k).elem)
            error('%s element %d is %s, expected %s.', busName, k, e.Name, srcs(k).elem);
        end
        src = [bname(srcs(k).blk) '/' num2str(srcs(k).port)];
        key = [srcs(k).blk ':' num2str(srcs(k).port)];
        if isKey(dims, key) && needsColumn(dims(key), e.Dimensions)
            rs = [sys '/Col_' e.Name];
            add_block('simulink/Math Operations/Reshape', rs, ...
                'OutputDimensionality', 'Column vector (2-D)', ...
                'Position', [x - 70, cy - h/2 + 30*(k-1), x - 40, cy - h/2 + 30*(k-1) + 20]);
            add_line(sys, src, ['Col_' e.Name '/1'], 'autorouting', 'smart');
            src = ['Col_' e.Name '/1'];
        end
        l = add_line(sys, src, [bcName '/' num2str(k)], 'autorouting', 'smart');
        nameLine(l, e.Name);
    end
end

function tf = needsColumn(compiled, elemDims)
% compiled = CompiledPortDimensions: [nDims d1 d2 ...]. 1-D vectors and row
% vectors need a Reshape to feed an [n 1] bus element.
    tf = numel(elemDims) == 2 && elemDims(2) == 1 && elemDims(1) > 1 && ...
         ~(compiled(1) == 2 && compiled(3) == 1);
end

function bs = addBusSelector(sys, bsName, srcBlk, signals)
% Bus Selector fed by output 1 of srcBlk, placed to its right.
    r  = get_param(srcBlk, 'Position');
    cy = (r(2) + r(4)) / 2;  h = max(40, 30 * numel(signals));
    bs = [sys '/' bsName];
    add_block('simulink/Signal Routing/Bus Selector', bs, ...
        'Position', [r(3) + 50, cy - h/2, r(3) + 58, cy + h/2]);
    add_line(sys, [bname(srcBlk) '/1'], [bsName '/1'], 'autorouting', 'smart');
    set_param(bs, 'OutputSignals', strjoin(signals, ','));
end

function bs = insertBusSelector(sys, inName, newInName, bsName, signals)
% Inport inName -> X  becomes  Inport newInName -> Bus Selector -> X.
    dst = dstPorts([sys '/' inName], 1);
    deleteAllLines([sys '/' inName]);
    set_param([sys '/' inName], 'Name', newInName);
    bs = addBusSelector(sys, bsName, [sys '/' newInName], signals);
    connect(sys, bs, 1, dst);
end

function packToGoto(sys, srcBlk, elems, bcName, busName, tag, dims)
% srcBlk outputs 1..n (to Gotos or Terminators) -> Bus Creator -> one Goto tag.
    gotos = {};
    for k = 1:numel(elems)
        d = dstBlocks(srcBlk, k);
        deleteLine(outLine(srcBlk, k));
        for j = 1:numel(d)
            if strcmp(get_param(d{j}, 'BlockType'), 'Goto')
                gotos{end + 1} = d{j}; %#ok<AGROW>
            else
                removeBlocks(d(j));                  % Terminator
            end
        end
    end
    srcs = struct('blk', repmat({srcBlk}, 1, numel(elems)), ...
                  'port', num2cell(1:numel(elems)), 'elem', elems);
    r = get_param(srcBlk, 'Position');
    addBusCreator(sys, bcName, busName, srcs, dims, [r(3) + 200, r(2), r(3) + 230, r(4)]);
    if isempty(gotos)
        bcPos = get_param([sys '/' bcName], 'Position');
        g = [sys '/Goto_' tag];
        add_block('simulink/Signal Routing/Goto', g, ...
            'Position', [bcPos(3) + 40, (bcPos(2)+bcPos(4))/2 - 10, bcPos(3) + 100, (bcPos(2)+bcPos(4))/2 + 10]);
    else
        g = gotos{1};
        removeBlocks(gotos(2:end));
    end
    set_param(g, 'GotoTag', tag);
    nameLine(add_line(sys, [bcName '/1'], [bname(g) '/1'], 'autorouting', 'smart'), tag);
    markTestPoint([sys '/' bcName]);
end

function unpackFromGoto(sys, elems, tag, bsName)
% From blocks with tags elems{k} -> one From tag -> Bus Selector -> same dsts.
    dsts = cell(size(elems));  froms = {};
    for k = 1:numel(elems)
        f = find_system(sys, 'SearchDepth', 1, 'BlockType', 'From', 'GotoTag', elems{k});
        for j = 1:numel(f)
            dsts{k} = [dsts{k}; dstPorts(f{j}, 1)];
            deleteAllLines(f{j});
            froms{end + 1} = f{j}; %#ok<AGROW>
        end
    end
    keep = froms{1};
    set_param(keep, 'GotoTag', tag);
    removeBlocks(froms(2:end));
    bs = addBusSelector(sys, bsName, keep, elems);
    for k = 1:numel(elems)
        connect(sys, bs, k, dsts{k});
    end
end

% =============================================================================
% Controller: add u_unsat and sat outputs
% =============================================================================
function addControllerOutputs(mdl, path)
    rt = sfroot;
    m  = rt.find('-isa', 'Simulink.BlockDiagram', 'Name', mdl);
    ch = m.find('-isa', 'Stateflow.EMChart', 'Path', path);
    code = ch.Script;
    oldHdr = 'function u_cmd = Controller(';
    oldSat = 'u_cmd = min(max(u, -ctrl.u_max), ctrl.u_max);';
    if ~contains(code, oldHdr) || ~contains(code, oldSat)
        error('Controller code is not the expected version; edit it by hand (see header of this file).');
    end
    code = strrep(code, oldHdr, 'function [u_cmd, u_unsat, sat] = Controller(');
    code = strrep(code, oldSat, sprintf([ ...
        'u_unsat = u;                          %% torque before saturation, N m\n' ...
        '%s\n' ...
        'sat = abs(u) > ctrl.u_max;            %% true per axis when clamped'], oldSat));
    ch.Script = code;

    setOut(ch, 'u_cmd',   'double',  1);
    setOut(ch, 'u_unsat', 'double',  2);
    setOut(ch, 'sat',     'boolean', 3);
end

function setOut(ch, name, type, port)
    d = ch.find('-isa', 'Stateflow.Data', 'Name', name);
    if isempty(d)
        d = Stateflow.Data(ch);
        d.Name = name;
    end
    d.Scope = 'Output';
    d.DataType = type;
    d.Props.Array.Size = '[3 1]';
    d.Port = port;
end

% =============================================================================
% Small helpers
% =============================================================================
function dims = probeDims(mdl, blocks)
% Compile once and record CompiledPortDimensions of every output of blocks.
    dims = containers.Map();
    feval(mdl, [], [], [], 'compile');
    c = onCleanup(@() feval(mdl, [], [], [], 'term'));
    for i = 1:numel(blocks)
        ph = get_param(blocks{i}, 'PortHandles');
        for k = 1:numel(ph.Outport)
            dims([blocks{i} ':' num2str(k)]) = get_param(ph.Outport(k), 'CompiledPortDimensions');
        end
    end
end

function b = srcBlock(blk, idx)
% Source block of input idx (or of each input in idx, as a cell).
    out = cell(1, numel(idx));
    for i = 1:numel(idx)
        sp = get_param(inLine(blk, idx(i)), 'SrcPortHandle');
        out{i} = get_param(sp, 'Parent');
    end
    if isscalar(idx), b = out{1}; else, b = out; end
end

function p = srcPort(blk, idx)
    p = get_param(get_param(inLine(blk, idx), 'SrcPortHandle'), 'PortNumber');
end

function d = dstBlocks(blk, idx)
% Destination blocks of outputs idx (cell, all branches).
    d = {};
    for i = idx
        dp = get_param(outLine(blk, i), 'DstPortHandle');
        for j = 1:numel(dp)
            if dp(j) ~= -1
                d{end + 1} = get_param(dp(j), 'Parent'); %#ok<AGROW>
            end
        end
    end
end

function d = dstPorts(blk, idx)
% {blockPath, portNumber} rows for every destination of output idx.
    dp = get_param(outLine(blk, idx), 'DstPortHandle');
    d = cell(0, 2);
    for j = 1:numel(dp)
        if dp(j) ~= -1
            d(end + 1, :) = {get_param(dp(j), 'Parent'), get_param(dp(j), 'PortNumber')}; %#ok<AGROW>
        end
    end
end

function connect(sys, srcBlk, srcIdx, dst)
    for j = 1:size(dst, 1)
        add_line(sys, [bname(srcBlk) '/' num2str(srcIdx)], ...
            [bname(dst{j, 1}) '/' num2str(dst{j, 2})], 'autorouting', 'smart');
    end
end

function l = inLine(blk, k)
    lh = get_param(blk, 'LineHandles');  l = lh.Inport(k);
    if l == -1, error('%s input %d is not connected.', blk, k); end
end

function l = outLine(blk, k)
    lh = get_param(blk, 'LineHandles');  l = lh.Outport(k);
    if l == -1, error('%s output %d is not connected.', blk, k); end
end

function deleteLine(l)
    if l ~= -1 && ishandle(l), delete_line(l); end
end

function deleteAllLines(blk)
    lh = get_param(blk, 'LineHandles');
    for f = fieldnames(lh)'
        for l = lh.(f{1})
            deleteLine(l);
        end
    end
end

function removeBlocks(blks)
    for i = 1:numel(blks)
        deleteAllLines(blks{i});
        delete_block(blks{i});
    end
end

function nameLine(l, name)
    set_param(l, 'Name', name);
end

function markTestPoint(blk)
    ph = get_param(blk, 'PortHandles');
    set_param(ph.Outport(1), 'TestPoint', 'on');
end

function n = bname(path)
% Block name as add_line wants it (slashes in names escaped).
    n = strrep(get_param(path, 'Name'), '/', '//');
end
