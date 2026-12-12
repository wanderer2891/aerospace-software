function convertStarTrackerToSubsystem(mdl)
%CONVERTSTARTRACKERTOSUBSYSTEM Replace the StarTracker MATLAB Function
%   block by a pure Simulink subsystem (basic blocks only, no toolbox), in
%   place, same name, position, ports and parameters.
%
%   load_system('cubesat_adcs');
%   convertStarTrackerToSubsystem          % mdl defaults to 'cubesat_adcs'
%
%   The model is NOT saved. Check it, run it, then save it yourself.
%   To undo, close it without saving:  close_system('cubesat_adcs', 0)
%
%   What it computes (same as the MATLAB code):
%       phi    = st.sigma .* n                       small error rotation, rad
%       dq     = qfromrotvec(phi) = [cos(a/2); sin(a/2)/a * phi],  a = |phi|
%       q      = q_true (x) dq                       Hamilton product
%       q      = q / |q|
%       q_meas = q if q(1) >= 0, else -q             scalar part kept >= 0
%       t_meas = t
%
%   Top level of the new StarTracker (no crossing lines):
%
%     q_true -> [to 1-D] ---------------------------> QMult -> QNormalize
%     sigma ----> (x) -> QFromRotVec ---------------> QMult      -> SignFix -> [to 4x1] -> q_meas
%     n -> [to 1-D] -^
%     t ---------------------------------------------------------------------> t_meas
%
%   Inside, vectors are 1-D (Selectors and Mux are simplest that way). The
%   output is reshaped back to 4x1, like the old block.
%   QMult and its Cross subsystem use local Goto/From to keep lines short.
%
%   Small difference: the MATLAB code switches to a series formula when
%   |phi| < 1e-12 rad. Here sin(a/2)/max(a, 1e-12) is used instead. With
%   noise this never happens in practice, and the error would be < 1e-12 rad.
%
%   Not carried over: connector lines from your annotations to the old
%   block. The annotations stay; reattach the lines by hand.

    if nargin < 1, mdl = 'cubesat_adcs'; end
    load_system(mdl);

    [parent, pos, src, dst, sigName, logOn] = removeOld(mdl, 'StarTracker');

    sys = [parent '/StarTracker'];
    newSubsystem(sys, pos, 'Ts_st', ...
        ['Star tracker: q_meas = q_true (x) qfromrotvec(st.sigma .* n), ' ...
         'normalized, scalar part >= 0. t_meas = t.']);

    % --- Top level ------------------------------------------------------------
    B(sys, 'Sources/In1',              'q_true',   [ 30  33  60  47]);
    B(sys, 'Sources/In1',              'n',        [ 30 125  60 139]);
    B(sys, 'Sources/In1',              't',        [ 30 193  60 207]);
    B(sys, 'Math Operations/Reshape',  'To1D_q',   [100  25 140  55], 'OutputDimensionality', '1-D array');
    B(sys, 'Math Operations/Reshape',  'To1D_n',   [100 117 140 147], 'OutputDimensionality', '1-D array');
    B(sys, 'Sources/Constant',         'sigma',    [100  90 140 110], 'Value', 'st.sigma', 'VectorParams1D', 'on');
    B(sys, 'Math Operations/Product',  'Scale',    [180  95 210 145], 'Inputs', '2', 'Multiplication', 'Element-wise(.*)');
    B(sys, 'Ports & Subsystems/Subsystem', 'QFromRotVec', [250 100 330 140]);
    B(sys, 'Ports & Subsystems/Subsystem', 'QMult',       [380  20 460 150]);
    B(sys, 'Ports & Subsystems/Subsystem', 'QNormalize',  [500  65 580 105]);
    B(sys, 'Ports & Subsystems/Subsystem', 'SignFix',     [620  65 700 105]);
    B(sys, 'Math Operations/Reshape',  'To4x1',    [740  70 780 100], 'OutputDimensionality', 'Column vector (2-D)');
    B(sys, 'Sinks/Out1',               'q_meas',   [820  78 850  92]);
    B(sys, 'Sinks/Out1',               't_meas',   [820 193 850 207]);

    buildQFromRotVec([sys '/QFromRotVec']);
    buildQMult([sys '/QMult']);
    buildQNormalize([sys '/QNormalize']);
    buildSignFix([sys '/SignFix']);

    L(sys, 'q_true/1',      'To1D_q/1');
    L(sys, 'To1D_q/1',      'QMult/1');
    L(sys, 'n/1',           'To1D_n/1');
    L(sys, 'sigma/1',       'Scale/1');
    L(sys, 'To1D_n/1',      'Scale/2');
    L(sys, 'Scale/1',       'QFromRotVec/1');
    L(sys, 'QFromRotVec/1', 'QMult/2');
    L(sys, 'QMult/1',       'QNormalize/1');
    L(sys, 'QNormalize/1',  'SignFix/1');
    L(sys, 'SignFix/1',     'To4x1/1');
    L(sys, 'To4x1/1',       'q_meas/1');
    L(sys, 't/1',           't_meas/1');
    nameOut(sys, 'Scale', 'phi');
    nameOut(sys, 'QFromRotVec', 'dq');

    reconnect(parent, sys, src, dst, sigName, logOn);
    fprintf(['StarTracker replaced by a Simulink subsystem in %s (not saved).\n' ...
             'Check it, then save_system(''%s''), or undo with close_system(''%s'', 0).\n'], ...
             parent, mdl, mdl);
end

% =========================================================================
% Sub-blocks
% =========================================================================
function buildQFromRotVec(s)
%   q = [cos(a/2); sin(a/2)/max(a,1e-12) * phi],  a = |phi|
    clearSub(s);
    B(s, 'Sources/In1',                         'phi',   [ 30 193  60 207]);
    B(s, 'Math Operations/Dot Product',         'Dot',   [120  90 150 130]);
    B(s, 'Math Operations/Sqrt',                'Norm',  [190 100 220 120]);
    B(s, 'Math Operations/Gain',                'Half',  [250  95 280 125], 'Gain', '0.5');
    B(s, 'Math Operations/Trigonometric Function', 'Cos', [330  30 370  50], 'Operator', 'cos');
    B(s, 'Math Operations/Trigonometric Function', 'Sin', [330 100 370 120], 'Operator', 'sin');
    B(s, 'Sources/Constant',                    'Eps',   [250 160 290 180], 'Value', '1e-12');
    B(s, 'Math Operations/MinMax',              'Max',   [330 140 360 180], 'Function', 'max', 'Inputs', '2');
    B(s, 'Math Operations/Divide',              'SinOverA', [420 100 450 160]);
    B(s, 'Math Operations/Product',             'ScaleVec', [500 140 530 210], 'Inputs', '2', 'Multiplication', 'Element-wise(.*)');
    B(s, 'Signal Routing/Mux',                  'Mux',   [580  20 585 220], 'Inputs', '2');
    B(s, 'Sinks/Out1',                          'q',     [630 113 660 127]);
    L(s, 'phi/1', 'Dot/1');   L(s, 'phi/1', 'Dot/2');
    L(s, 'Dot/1', 'Norm/1');
    L(s, 'Norm/1', 'Half/1');
    L(s, 'Half/1', 'Cos/1');  L(s, 'Half/1', 'Sin/1');
    L(s, 'Norm/1', 'Max/1');  L(s, 'Eps/1', 'Max/2');
    L(s, 'Sin/1', 'SinOverA/1');  L(s, 'Max/1', 'SinOverA/2');
    L(s, 'SinOverA/1', 'ScaleVec/1');  L(s, 'phi/1', 'ScaleVec/2');
    L(s, 'Cos/1', 'Mux/1');   L(s, 'ScaleVec/1', 'Mux/2');
    L(s, 'Mux/1', 'q/1');
    nameOut(s, 'Norm', 'a');
end

function buildQMult(s)
%   q = p (x) r = [p0*r0 - pv.rv ;  p0*rv + r0*pv + pv x rv]
    clearSub(s);
    % Inputs, split, and Gotos (left column)
    B(s, 'Sources/In1', 'p', [ 30  53  60  67]);
    B(s, 'Sources/In1', 'r', [ 30 173  60 187]);
    sel(s, 'p0_sel', '1',     [120  30 160  50], 4);  goto(s, 'p0', [200  30 240  50]);
    sel(s, 'pv_sel', '[2 3 4]', [120  70 160  90], 4);  goto(s, 'pv', [200  70 240  90]);
    sel(s, 'r0_sel', '1',     [120 150 160 170], 4);  goto(s, 'r0', [200 150 240 170]);
    sel(s, 'rv_sel', '[2 3 4]', [120 190 160 210], 4);  goto(s, 'rv', [200 190 240 210]);
    L(s, 'p/1', 'p0_sel/1');  L(s, 'p/1', 'pv_sel/1');
    L(s, 'r/1', 'r0_sel/1');  L(s, 'r/1', 'rv_sel/1');
    L(s, 'p0_sel/1', 'Goto_p0/1');  L(s, 'pv_sel/1', 'Goto_pv/1');
    L(s, 'r0_sel/1', 'Goto_r0/1');  L(s, 'rv_sel/1', 'Goto_rv/1');

    % Scalar part: p0*r0 - pv.rv
    from(s, 'p0', 'From_p0a', [320  20 360  40]);
    from(s, 'r0', 'From_r0a', [320  50 360  70]);
    from(s, 'pv', 'From_pva', [320  90 360 110]);
    from(s, 'rv', 'From_rva', [320 120 360 140]);
    B(s, 'Math Operations/Product',     'P0R0', [400  25 430  65], 'Inputs', '2');
    B(s, 'Math Operations/Dot Product', 'PvRv', [400  95 430 135]);
    B(s, 'Math Operations/Sum',         'SumS', [480  40 510 120], 'Inputs', '+-', 'IconShape', 'rectangular');
    L(s, 'From_p0a/1', 'P0R0/1');  L(s, 'From_r0a/1', 'P0R0/2');
    L(s, 'From_pva/1', 'PvRv/1');  L(s, 'From_rva/1', 'PvRv/2');
    L(s, 'P0R0/1', 'SumS/1');      L(s, 'PvRv/1', 'SumS/2');

    % Vector part: p0*rv + r0*pv + pv x rv
    from(s, 'p0', 'From_p0b', [320 180 360 200]);
    from(s, 'rv', 'From_rvb', [320 210 360 230]);
    from(s, 'r0', 'From_r0b', [320 250 360 270]);
    from(s, 'pv', 'From_pvb', [320 280 360 300]);
    from(s, 'pv', 'From_pvc', [320 320 360 340]);
    from(s, 'rv', 'From_rvc', [320 350 360 370]);
    B(s, 'Math Operations/Product', 'P0Rv', [400 185 430 225], 'Inputs', '2', 'Multiplication', 'Element-wise(.*)');
    B(s, 'Math Operations/Product', 'R0Pv', [400 255 430 295], 'Inputs', '2', 'Multiplication', 'Element-wise(.*)');
    B(s, 'Ports & Subsystems/Subsystem', 'Cross', [400 325 460 365]);
    buildCross([s '/Cross']);
    B(s, 'Math Operations/Sum', 'SumV', [510 190 540 360], 'Inputs', '+++', 'IconShape', 'rectangular');
    L(s, 'From_p0b/1', 'P0Rv/1');  L(s, 'From_rvb/1', 'P0Rv/2');
    L(s, 'From_r0b/1', 'R0Pv/1');  L(s, 'From_pvb/1', 'R0Pv/2');
    L(s, 'From_pvc/1', 'Cross/1'); L(s, 'From_rvc/1', 'Cross/2');
    L(s, 'P0Rv/1', 'SumV/1');  L(s, 'R0Pv/1', 'SumV/2');  L(s, 'Cross/1', 'SumV/3');

    B(s, 'Signal Routing/Mux', 'Mux', [590 60 595 300], 'Inputs', '2');
    B(s, 'Sinks/Out1', 'q', [640 173 670 187]);
    L(s, 'SumS/1', 'Mux/1');  L(s, 'SumV/1', 'Mux/2');  L(s, 'Mux/1', 'q/1');
end

function buildCross(s)
%   c = a x b = a([2 3 1]).*b([3 1 2]) - a([3 1 2]).*b([2 3 1])
    clearSub(s);
    B(s, 'Sources/In1', 'a', [ 30  53  60  67]);
    B(s, 'Sources/In1', 'b', [ 30 133  60 147]);
    goto(s, 'a', [100  50 140  70]);
    goto(s, 'b', [100 130 140 150]);
    L(s, 'a/1', 'Goto_a/1');  L(s, 'b/1', 'Goto_b/1');
    from(s, 'a', 'From_a1', [200  20 240  40]);  sel(s, 'a231', '[2 3 1]', [270  20 310  40], 3);
    from(s, 'b', 'From_b1', [200  60 240  80]);  sel(s, 'b312', '[3 1 2]', [270  60 310  80], 3);
    from(s, 'a', 'From_a2', [200 120 240 140]);  sel(s, 'a312', '[3 1 2]', [270 120 310 140], 3);
    from(s, 'b', 'From_b2', [200 160 240 180]);  sel(s, 'b231', '[2 3 1]', [270 160 310 180], 3);
    L(s, 'From_a1/1', 'a231/1');  L(s, 'From_b1/1', 'b312/1');
    L(s, 'From_a2/1', 'a312/1');  L(s, 'From_b2/1', 'b231/1');
    B(s, 'Math Operations/Product', 'Prod1', [350  25 380  75], 'Inputs', '2', 'Multiplication', 'Element-wise(.*)');
    B(s, 'Math Operations/Product', 'Prod2', [350 125 380 175], 'Inputs', '2', 'Multiplication', 'Element-wise(.*)');
    L(s, 'a231/1', 'Prod1/1');  L(s, 'b312/1', 'Prod1/2');
    L(s, 'a312/1', 'Prod2/1');  L(s, 'b231/1', 'Prod2/2');
    B(s, 'Math Operations/Sum', 'Diff', [430 40 460 160], 'Inputs', '+-', 'IconShape', 'rectangular');
    B(s, 'Sinks/Out1', 'c', [500 93 530 107]);
    L(s, 'Prod1/1', 'Diff/1');  L(s, 'Prod2/1', 'Diff/2');  L(s, 'Diff/1', 'c/1');
end

function buildQNormalize(s)
%   q_out = q / sqrt(q.q)
    clearSub(s);
    B(s, 'Sources/In1',                 'q',     [ 30  33  60  47]);
    B(s, 'Math Operations/Dot Product', 'Dot',   [130 110 160 150]);
    B(s, 'Math Operations/Sqrt',        'Norm',  [200 120 230 140]);
    B(s, 'Math Operations/Divide',      'Div',   [300  30 330 100]);
    B(s, 'Sinks/Out1',                  'q_out', [380  58 410  72]);
    L(s, 'q/1', 'Div/1');
    L(s, 'q/1', 'Dot/1');  L(s, 'q/1', 'Dot/2');
    L(s, 'Dot/1', 'Norm/1');
    L(s, 'Norm/1', 'Div/2');
    L(s, 'Div/1', 'q_out/1');
end

function buildSignFix(s)
%   q_out = q if q(1) >= 0, else -q
    clearSub(s);
    B(s, 'Sources/In1',              'q',     [ 30  33  60  47]);
    sel(s, 'q0', '1',                         [150  70 190  90], 4);
    B(s, 'Math Operations/Gain',     'Neg',   [150 110 190 130], 'Gain', '-1');
    B(s, 'Signal Routing/Switch',    'Switch',[300  20 340 140], 'Criteria', 'u2 >= Threshold', 'Threshold', '0');
    B(s, 'Sinks/Out1',               'q_out', [390  73 420  87]);
    L(s, 'q/1', 'Switch/1');
    L(s, 'q/1', 'q0/1');   L(s, 'q0/1', 'Switch/2');
    L(s, 'q/1', 'Neg/1');  L(s, 'Neg/1', 'Switch/3');
    L(s, 'Switch/1', 'q_out/1');
end

% =========================================================================
% Helpers
% =========================================================================
function B(sys, lib, name, pos, varargin)
    add_block(['simulink/' lib], [sys '/' name], 'Position', pos, varargin{:});
end

function L(sys, a, b)
    add_line(sys, a, b, 'autorouting', 'smart');
end

function sel(sys, name, idx, pos, width)
%   1-D Selector. width = number of elements of the input. It must be set
%   before Indices, because Simulink checks Indices against it (default 3).
    B(sys, 'Signal Routing/Selector', name, pos, 'NumberOfDimensions', '1', ...
      'IndexOptions', 'Index vector (dialog)', 'InputPortWidth', num2str(width), ...
      'Indices', idx);
end

function goto(sys, tag, pos)
    B(sys, 'Signal Routing/Goto', ['Goto_' tag], pos, 'GotoTag', tag, ...
      'TagVisibility', 'local', 'ShowName', 'off');
end

function from(sys, tag, name, pos)
    B(sys, 'Signal Routing/From', name, pos, 'GotoTag', tag, 'ShowName', 'off');
end

function clearSub(s)
    Simulink.SubSystem.deleteContents(s);
end

function nameOut(sys, blk, name)
    ph = get_param([sys '/' blk], 'PortHandles');
    set_param(get_param(ph.Outport(1), 'Line'), 'Name', name);
end

function newSubsystem(sys, pos, Ts, descr)
    add_block('simulink/Ports & Subsystems/Subsystem', sys, 'Position', pos);
    Simulink.SubSystem.deleteContents(sys);
    set_param(sys, 'TreatAsAtomicUnit', 'on', 'SystemSampleTime', Ts, ...
              'Description', descr);
end

function [parent, pos, src, dst, sigName, logOn] = removeOld(mdl, name)
%   Find the MATLAB Function block, remember its wiring, delete it.
    old = find_system(mdl, 'LookUnderMasks', 'all', 'FollowLinks', 'on', ...
                      'BlockType', 'SubSystem', 'Name', name);
    if isempty(old), error('No block named %s in %s.', name, mdl); end
    old = old{1};
    if ~strcmp(get_param(old, 'SFBlockType'), 'MATLAB Function')
        error('%s is not a MATLAB Function block (already converted?).', old);
    end
    parent = get_param(old, 'Parent');
    pos    = get_param(old, 'Position');
    lh = get_param(old, 'LineHandles');
    ph = get_param(old, 'PortHandles');
    nIn = numel(lh.Inport);  nOut = numel(lh.Outport);
    src = zeros(1, nIn);
    for k = 1:nIn
        src(k) = get_param(lh.Inport(k), 'SrcPortHandle');
    end
    dst = cell(1, nOut);  sigName = cell(1, nOut);  logOn = false(1, nOut);
    for k = 1:nOut
        dst{k}     = get_param(lh.Outport(k), 'DstPortHandle');
        sigName{k} = get_param(lh.Outport(k), 'Name');
        logOn(k)   = strcmp(get_param(ph.Outport(k), 'DataLogging'), 'on');
    end
    % Input lines: delete only the segment into the block, so a source that
    % also feeds other blocks keeps its other branches.
    for k = 1:nIn
        sb = get_param(get_param(src(k), 'Parent'), 'Name');
        sp = get_param(src(k), 'PortNumber');
        delete_line(parent, sprintf('%s/%d', sb, sp), sprintf('%s/%d', name, k));
    end
    for k = 1:nOut
        delete_line(lh.Outport(k));
    end
    delete_block(old);
end

function reconnect(parent, sys, src, dst, sigName, logOn)
%   Wire the new block like the old one, restore names and logging.
    nph = get_param(sys, 'PortHandles');
    for k = 1:numel(src)
        add_line(parent, src(k), nph.Inport(k), 'autorouting', 'smart');
    end
    for k = 1:numel(dst)
        for d = dst{k}(:).'
            add_line(parent, nph.Outport(k), d, 'autorouting', 'smart');
        end
        ln = get_param(nph.Outport(k), 'Line');
        if ~isempty(sigName{k}), set_param(ln, 'Name', sigName{k}); end
        if logOn(k), set_param(nph.Outport(k), 'DataLogging', 'on'); end
    end
end
