function cubeSatInitEverything(varargin)
%CUBESTATINITEVERYTHING Get cubesat_adcs ready for code generation. Safe to re-run.
%
%   cubeStatInitEverything                  init everything, load the model
%   cubeStatInitEverything('Open', true)    same, and open the model window
%   cubeStatInitEverything('Build', true)   same, then generate the code (slbuild)
%
%   Steps
%     1. Path       puts this folder on the MATLAB path (the MATLAB Function
%                   blocks call qmult.m, qconj.m, qfromrotvec.m, skew.m,
%                   mekf_propagate.m, mekf_update.m).
%     2. Dictionary opens cubesat_adcs_data.sldd and syncs Design Data with
%                   cubesat_params.m (one entry per top-level field of P).
%     3. Busses     syncs the BUS_* objects from defineCubeSatBuses.m into
%                   Design Data.
%     4. Config     makes main_cfg (Configurations section) generate code only:
%                   grt.tlc, GenCodeOnly on, all logging off, C API on, solver
%                   step and stop time from cubesat_params.m. Other settings in
%                   main_cfg are kept. If main_cfg is missing it is created
%                   from cubesat_config.m.
%     5. Save       saves the dictionary, only if something changed.
%     6. Folders    sends slprj/ and cubesat_adcs_grt_rtw/ to this folder,
%                   whatever the current folder is (this MATLAB session only).
%     7. Model      loads cubesat_adcs.slx and checks it is linked to the
%                   dictionary and uses main_cfg through a ConfigSetRef.
%
%   The model file is NEVER modified or saved by this script. If a check in
%   step 7 fails, it stops with an error saying what to fix.
%
%   Then generate the code:   slbuild('cubesat_adcs')
%
%   Replaces setupCubeSat.m and setCubeSatCodegenConfig.m (now in
%   legacy/building_scripts, together with the one-time model-building
%   scripts).

    opts = inputParser;
    addParameter(opts, 'Open',  false, @(x) islogical(x) || isnumeric(x));
    addParameter(opts, 'Build', false, @(x) islogical(x) || isnumeric(x));
    parse(opts, varargin{:});

    root   = fileparts(mfilename('fullpath'));
    mdl    = 'cubesat_adcs';
    ddName = 'cubesat_adcs_data.sldd';
    ddFile = fullfile(root, ddName);

    fprintf('cubeStatInitEverything: %s\n', root);

    % --- 1. Path ----------------------------------------------------------
    if ~any(strcmp(strsplit(path, pathsep), root))
        addpath(root);
        fprintf('  Added to path: %s\n', root);
    end

    % --- 2. Dictionary + parameters --------------------------------------
    if ~isfile(ddFile)
        error('cubeStatInitEverything:noDictionary', ...
              'Data dictionary not found: %s', ddFile);
    end
    dd   = Simulink.data.dictionary.open(ddFile);
    dsec = getSection(dd, 'Design Data');

    P     = cubesat_params();
    names = fieldnames(P);
    nPar  = 0;
    for k = 1:numel(names)
        nPar = nPar + syncEntry(dsec, names{k}, P.(names{k}));
    end
    fprintf('  Parameters: %d entries, %d changed\n', numel(names), nPar);

    % --- 3. Busses --------------------------------------------------------
    %   Dry run of defineCubeSatBuses (its summary table is not printed), then
    %   write only the busses that differ, so the .sldd is not rewritten for
    %   nothing.
    [~, buses] = evalc('defineCubeSatBuses()');
    bnames = fieldnames(buses);
    nBus   = 0;
    for k = 1:numel(bnames)
        nBus = nBus + syncEntry(dsec, bnames{k}, buses.(bnames{k}));
    end
    fprintf('  Busses:     %d objects, %d changed\n', numel(bnames), nBus);

    % --- 4. Configuration main_cfg (code generation only) ----------------
    nCfg = syncConfig(getSection(dd, 'Configurations'), P);
    fprintf('  main_cfg:   %d settings changed\n', nCfg);

    % --- 5. Save the dictionary -------------------------------------------
    if dd.HasUnsavedChanges
        saveChanges(dd);
        fprintf('  Saved %s\n', ddName);
    end

    % --- 6. Generated-file folders ----------------------------------------
    Simulink.fileGenControl('set', 'CacheFolder', root, ...
                                   'CodeGenFolder', root, 'createDir', true);

    % --- 7. Model -----------------------------------------------------------
    if opts.Results.Open
        open_system(fullfile(root, [mdl '.slx']));
    else
        load_system(fullfile(root, [mdl '.slx']));
    end
    checkModel(mdl, ddName);

    fprintf(['%s ready: GenCodeOnly=%s, target=%s, C API signals=%s, ' ...
             'signal logging=%s\n'], mdl, ...
        get_param(mdl, 'GenCodeOnly'), get_param(mdl, 'SystemTargetFile'), ...
        get_param(mdl, 'RTWCAPISignals'), get_param(mdl, 'SignalLogging'));

    if opts.Results.Build
        slbuild(mdl);
        fprintf('Code generated in %s\n', fullfile(root, [mdl '_grt_rtw']));
    else
        fprintf('Generate the code with:  slbuild(''%s'')\n', mdl);
    end
end

% =========================================================================
function changed = syncEntry(section, name, value)
%   Add or update one dictionary entry; returns 1 if it was written.
    changed = 0;
    if ~exist(section, name)
        addEntry(section, name, value);
        fprintf('    added   %s\n', name);
        changed = 1;
        return
    end
    entry = getEntry(section, name);
    if ~isequal(getValue(entry), value)
        setValue(entry, value);
        fprintf('    updated %s\n', name);
        changed = 1;
    end
end

function nChanged = syncConfig(csec, P)
%   Enforce the code-generation-only settings on main_cfg; keep the rest.
    if ~exist(csec, 'main_cfg')
        addEntry(csec, 'main_cfg', cubesat_config(P));
        fprintf('    created main_cfg from cubesat_config.m\n');
        nChanged = 1;
        return
    end
    entry = getEntry(csec, 'main_cfg');
    cs    = getValue(entry);
    nChanged = 0;

    if ~strcmp(get_param(cs, 'SystemTargetFile'), 'grt.tlc')
        switchTarget(cs, 'grt.tlc', []);
        fprintf('    SystemTargetFile -> grt.tlc\n');
        nChanged = nChanged + 1;
    end

    target = { ...
        'SolverType',     'Fixed-step';        ...
        'Solver',         'ode4';              ...
        'FixedStep',      num2str(P.sim_dt);   ... % from cubesat_params.m
        'StopTime',       num2str(P.sim_tf);   ... % from cubesat_params.m
        'EnableMultiTasking', 'off';           ... % single-tasking (harness assumes it)
        'GenCodeOnly',    'on';                ... % slbuild writes code + makefile, no compile
        'SignalLogging',  'off';               ... % no logsout
        'DSMLogging',     'off';               ... % no dsmout
        'SaveTime',       'off';               ... % no tout
        'SaveOutput',     'off';               ... % no yout
        'SaveState',      'off';               ... % no xout
        'SaveFinalState', 'off';               ... % no xFinal
        'MatFileLogging', 'off';               ... % no rt_logging in the generated code
        'RTWCAPISignals', 'on';                ... % C API: test points (all BUS_* signals)
        'RTWCAPIParams',  'on';                ... % C API: tunable parameters
        'RTWCAPIStates',  'on';                ... % C API: states
        'RTWCAPIRootIO',  'on'};                   % C API: root Inports/Outports

    for k = 1:size(target, 1)
        name = target{k, 1};
        want = target{k, 2};
        have = get_param(cs, name);
        if ~strcmp(have, want)
            set_param(cs, name, want);
            fprintf('    %-18s %s -> %s\n', name, have, want);
            nChanged = nChanged + 1;
        end
    end
    if nChanged > 0
        setValue(entry, cs);
    end
end

function checkModel(mdl, ddName)
%   Read-only checks. The model is not changed.
    if ~strcmp(get_param(mdl, 'DataDictionary'), ddName)
        error('cubeStatInitEverything:dictionaryLink', ...
            ['%s is linked to "%s", expected "%s".\nFix: set_param(''%s'', ' ...
             '''DataDictionary'', ''%s''); save_system(''%s'')'], ...
            mdl, get_param(mdl, 'DataDictionary'), ddName, mdl, ddName, mdl);
    end
    active = getActiveConfigSet(mdl);
    if ~isa(active, 'Simulink.ConfigSetRef') || ~strcmp(active.SourceName, 'main_cfg')
        error('cubeStatInitEverything:configRef', ...
            ['The active configuration of %s is "%s", not a reference to ' ...
             'main_cfg.\nFix: setActiveConfigSet(''%s'', ''main_cfg_ref''); ' ...
             'save_system(''%s'')'], mdl, active.Name, mdl, mdl);
    end
    if strcmp(get_param(mdl, 'Dirty'), 'on')
        warning('cubeStatInitEverything:dirty', ...
            '%s has unsaved changes in memory; slbuild will use them.', mdl);
    end
end
