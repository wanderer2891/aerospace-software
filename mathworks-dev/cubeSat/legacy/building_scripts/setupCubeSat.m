function setupCubeSat(varargin)
%SETUPCUBESAT Set up the CubeSat attitude simulation. Safe to run again.
%
%   setupCubeSat                   sync dictionary and config; build the model only if missing
%   setupCubeSat('Rebuild', true)  also rebuild cubesat_adcs.slx from scratch
%
%   What it does:
%     1. Puts this folder on the MATLAB path if it is not there yet
%        (the MATLAB Function blocks call qmult.m, mekf_update.m, ...).
%     2. Creates or opens cubesat_adcs_data.sldd and syncs it with
%        cubesat_params.m (Design Data) and cubesat_config.m (main_cfg).
%        Nothing is written to the base workspace.
%     3. Builds cubesat_adcs.slx if needed, links it to the dictionary and
%        makes a ConfigSetRef to main_cfg the active configuration.
%
%   Then run:   out = sim('cubesat_adcs');  plotCubeSatResults(out);

    opts = inputParser;
    addParameter(opts, 'Rebuild', false, @islogical);
    parse(opts, varargin{:});

    root    = fileparts(mfilename('fullpath'));
    mdl     = 'cubesat_adcs';
    mdlFile = fullfile(root, [mdl '.slx']);
    ddName  = 'cubesat_adcs_data.sldd';
    ddFile  = fullfile(root, ddName);

    % --- 1. Path -----------------------------------------------------------
    if ~any(strcmpi(strsplit(path, pathsep), root))
        addpath(root);
        fprintf('  Added to path: %s\n', root);
    end

    % --- 2. Data dictionary -----------------------------------------------
    P  = cubesat_params();
    dd = setupDataDictionary(ddFile, P);

    % --- 3. Model ------------------------------------------------------------
    if opts.Results.Rebuild || ~isfile(mdlFile)
        buildCubeSatModel(mdl, mdlFile, ddName);
    end
    setupModel(mdl, ddName);

    if dd.HasUnsavedChanges
        saveChanges(dd);
        fprintf('  Saved %s\n', ddName);
    end
    if strcmp(get_param(mdl, 'Dirty'), 'on')
        save_system(mdl);
        fprintf('  Saved %s.slx\n', mdl);
    end
    open_system(mdl);
    fprintf('CubeSat model ready. Run: out = sim(''%s''); plotCubeSatResults(out);\n', mdl);
end

% -------------------------------------------------------------------------
function dd = setupDataDictionary(ddFile, P)
    if isfile(ddFile)
        dd = Simulink.data.dictionary.open(ddFile);
    else
        dd = Simulink.data.dictionary.create(ddFile);
        fprintf('  Created data dictionary: %s\n', ddFile);
    end
    if isprop(dd, 'EnableAccessToBaseWorkspace') && dd.EnableAccessToBaseWorkspace
        dd.EnableAccessToBaseWorkspace = false;
    end

    % Parameters -> Design Data, one entry per top-level field
    dsec  = getSection(dd, 'Design Data');
    names = fieldnames(P);
    for k = 1:numel(names)
        syncEntry(dsec, names{k}, P.(names{k}));
    end

    % Configuration set -> Configurations
    syncEntry(getSection(dd, 'Configurations'), 'main_cfg', cubesat_config(P));
end

function syncEntry(section, name, value)
    if ~exist(section, name)
        addEntry(section, name, value);
        fprintf('  Added %s to dictionary\n', name);
        return;
    end
    entry = getEntry(section, name);
    if isa(value, 'Simulink.ConfigSet')
        same = isequal(configParams(getValue(entry)), configParams(value));
    else
        same = isequal(getValue(entry), value);
    end
    if ~same
        setValue(entry, value);
        fprintf('  Updated %s in dictionary\n', name);
    end
end

function p = configParams(cs)
%   Name/value list of all settable parameters, used only for comparison
    names = sort(fieldnames(get_param(cs, 'ObjectParameters')));
    p = cell(numel(names), 2);
    for k = 1:numel(names)
        p{k,1} = names{k};
        try
            p{k,2} = cs.get_param(names{k});
        catch
            p{k,2} = [];
        end
    end
end

function setupModel(mdl, ddName)
    load_system(mdl);
    if ~strcmp(get_param(mdl, 'DataDictionary'), ddName)
        set_param(mdl, 'DataDictionary', ddName);
        fprintf('  Linked %s to %s\n', mdl, ddName);
    end

    refName = '';
    csNames = getConfigSets(mdl);
    for k = 1:numel(csNames)
        c = getConfigSet(mdl, csNames{k});
        if isa(c, 'Simulink.ConfigSetRef') && strcmp(c.SourceName, 'main_cfg')
            refName = csNames{k};
            break;
        end
    end
    if isempty(refName)
        ref = Simulink.ConfigSetRef;
        ref.Name       = 'main_cfg_ref';
        ref.SourceName = 'main_cfg';
        attachConfigSet(mdl, ref, true);
        refName = ref.Name;
        fprintf('  Attached config reference %s -> main_cfg\n', refName);
    end
    active = getActiveConfigSet(mdl);
    if ~strcmp(active.Name, refName)
        setActiveConfigSet(mdl, refName);
        fprintf('  Active configuration is now %s\n', refName);
    end

    % Drop the default local configuration so main_cfg is the only one
    csNames = getConfigSets(mdl);
    for k = 1:numel(csNames)
        if ~strcmp(csNames{k}, refName) && ...
           ~isa(getConfigSet(mdl, csNames{k}), 'Simulink.ConfigSetRef')
            detachConfigSet(mdl, csNames{k});
            fprintf('  Removed local configuration %s\n', csNames{k});
        end
    end
end
