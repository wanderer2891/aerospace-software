function setCubeSatCodegenConfig()
%SETCUBESATCODEGENCONFIG Make main_cfg generate code only, no logging, with the C API.
%
%   Edits main_cfg in cubesat_adcs_data.sldd in place and saves the
%   dictionary. Only the settings listed below change; everything else in
%   main_cfg (stop time, step size, solver, ...) is kept as it is now.
%   The model file is not opened or changed: it uses main_cfg through its
%   ConfigSetRef main_cfg_ref, so the change applies to it directly.
%
%   Safe to run more than once. It does NOT rebuild anything.
%
%   Run from this folder:   setCubeSatCodegenConfig

    root   = fileparts(mfilename('fullpath'));
    ddFile = fullfile(root, 'cubesat_adcs_data.sldd');

    target = { ...
        'GenCodeOnly',    'on';   ... % build = generate code, no compile
        'SignalLogging',  'off';  ... % no logsout
        'DSMLogging',     'off';  ... % no dsmout
        'SaveTime',       'off';  ... % no tout
        'SaveOutput',     'off';  ... % no yout
        'SaveState',      'off';  ... % no xout
        'SaveFinalState', 'off';  ... % no xFinal
        'MatFileLogging', 'off';  ... % no MAT-file logging in generated code
        ... % C API: cubesat_adcs_capi.c/.h describe every test point, state,
        ... % tunable parameter and root I/O (name, address, type, dims), used
        ... % by matlab_api.cpp for lookups by name such as "plantState.q_true".
        'RTWCAPISignals', 'on';   ... % block outputs: test points (all BUS_* signals)
        'RTWCAPIParams',  'on';   ... % tunable parameters
        'RTWCAPIStates',  'on';   ... % continuous and discrete states
        'RTWCAPIRootIO',  'on'};      % root-level Inports/Outports

    dd    = Simulink.data.dictionary.open(ddFile);
    sec   = getSection(dd, 'Configurations');
    entry = getEntry(sec, 'main_cfg');
    cs    = getValue(entry);

    fprintf('main_cfg in %s (target %s)\n', ddFile, get_param(cs, 'SystemTargetFile'));
    nChanged = 0;
    for k = 1:size(target, 1)
        name = target{k, 1};
        want = target{k, 2};
        have = get_param(cs, name);
        if strcmp(have, want)
            fprintf('  %-15s %s (already)\n', name, have);
        else
            set_param(cs, name, want);
            fprintf('  %-15s %s -> %s\n', name, have, want);
            nChanged = nChanged + 1;
        end
    end

    if nChanged > 0
        setValue(entry, cs);
        saveChanges(dd);
        fprintf('Saved %s (%d settings changed).\n', ddFile, nChanged);
    else
        fprintf('Nothing to change.\n');
    end
    close(dd);

    % If the model is open, show what it now sees through main_cfg_ref.
    if bdIsLoaded('cubesat_adcs')
        fprintf('cubesat_adcs now: GenCodeOnly=%s, SignalLogging=%s\n', ...
            get_param('cubesat_adcs', 'GenCodeOnly'), ...
            get_param('cubesat_adcs', 'SignalLogging'));
    end
end
