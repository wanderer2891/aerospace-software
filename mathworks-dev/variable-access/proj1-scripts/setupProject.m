function prj = setupProject()
%SETUPPROJECT Create (first run) or open (later runs) the variable-access
%   Simulink project, then set up the data dictionary (telemetryBus_t and
%   main_cfg) and link it to mainModel through a ConfigSetRef.
%   Safe to run more than once. Nothing is written to the base workspace.
%
%   Expected layout (the project root is the parent of this script's folder):
%     variable-access\
%       proj1\               mainModel.slx, mainModel_data.sldd
%       proj1-scripts\       setupProject.m, generateConfig.m, createBus_*.m
%       initEnvironment.m
%       codegen\             generated code  (created here, keep out of Git)
%       cache\               Simulink cache  (created here, keep out of Git)

    projectRoot = fileparts(fileparts(mfilename('fullpath')));
    projectName = 'variable-access';

    % --- 1. Create or open the project ------------------------------------
    if isProjectOpenAt(projectRoot)
        prj = currentProject;
        fprintf('Project already open: %s\n', prj.RootFolder);
    elseif ~isempty(dir(fullfile(projectRoot, '*.prj')))
        prj = openProject(projectRoot);
        fprintf('Opened existing project: %s\n', prj.RootFolder);
    else
        prj = matlab.project.createProject('Folder', projectRoot, ...
                                           'Name',   projectName);
        fprintf('Created new project: %s\n', prj.RootFolder);
    end

    % --- 2. Source folders: in the project and on the project path --------
    %     (this replaces the addpath calls in initEnvironment.m)
    pathFolders = {'proj1', 'proj1-scripts'};
    for k = 1:numel(pathFolders)
        f = fullfile(projectRoot, pathFolders{k});
        if ~isfolder(f)
            mkdir(f);
        end
        addMissingFiles(prj, f);
        if ~isOnProjectPath(prj, f)
            addPath(prj, f);
            fprintf('  Added to project path: %s\n', pathFolders{k});
        end
    end

    % Loose files at the root that belong in the project
    rootFiles = {'initEnvironment.m', '.gitignore'};
    for k = 1:numel(rootFiles)
        fp = fullfile(projectRoot, rootFiles{k});
        if isfile(fp) && isempty(findFile(prj, fp))
            addFile(prj, fp);
            fprintf('  Added file to project: %s\n', rootFiles{k});
        end
    end

    % --- 3. Build artifacts: codegen\ and cache\ at the root --------------
    codegenFolder = fullfile(projectRoot, 'codegen');
    cacheFolder   = fullfile(projectRoot, 'cache');
    if ~isfolder(codegenFolder), mkdir(codegenFolder); end
    if ~isfolder(cacheFolder),   mkdir(cacheFolder);   end
    if ~strcmp(char(prj.SimulinkCodeGenFolder), codegenFolder)
        prj.SimulinkCodeGenFolder = codegenFolder;
        fprintf('  Code generation folder: %s\n', codegenFolder);
    end
    if ~strcmp(char(prj.SimulinkCacheFolder), cacheFolder)
        prj.SimulinkCacheFolder = cacheFolder;
        fprintf('  Simulink cache folder: %s\n', cacheFolder);
    end

    % --- 4. Data dictionary: telemetryBus_t and main_cfg -------------------
    %     Everything lives in the dictionary, nothing in the base workspace.
    modelName = 'mainModel';
    ddName    = 'mainModel_data.sldd';
    ddFile    = fullfile(projectRoot, 'proj1', ddName);
    dd = setupDataDictionary(ddFile);
    if isempty(findFile(prj, ddFile))
        addFile(prj, ddFile);
        fprintf('  Added file to project: %s\n', ddName);
    end

    % --- 5. Model: link dictionary, reference main_cfg, make it active -----
    setupModel(modelName, ddName);

    % Save only what actually changed
    if dd.HasUnsavedChanges
        saveChanges(dd);
        fprintf('  Saved %s\n', ddName);
    end
    if strcmp(get_param(modelName, 'Dirty'), 'on')
        save_system(modelName);
        fprintf('  Saved %s.slx\n', modelName);
    end

    fprintf('Project ready.\n');
end

% -------------------------------------------------------------------------
function dd = setupDataDictionary(ddFile)
%   Creates the dictionary on first run, then keeps its entries in sync with
%   createBus_telemetryBus_t.m and generateConfig.m (the scripts are the
%   source of truth).
    if isfile(ddFile)
        dd = Simulink.data.dictionary.open(ddFile);
    else
        dd = Simulink.data.dictionary.create(ddFile);
        fprintf('  Created data dictionary: %s\n', ddFile);
    end

    % Do not let the dictionary fall back to base workspace variables
    if isprop(dd, 'EnableAccessToBaseWorkspace') && dd.EnableAccessToBaseWorkspace
        dd.EnableAccessToBaseWorkspace = false;
    end

    % Bus definition -> Design Data section
    bus = createBus_telemetryBus_t();
    syncEntry(getSection(dd, 'Design Data'), 'telemetryBus_t', bus);

    % Configuration set -> Configurations section
    cs = generateConfig();
    cs.Name = 'main_cfg';
    syncEntry(getSection(dd, 'Configurations'), 'main_cfg', cs);
end

function syncEntry(section, name, value)
    if ~exist(section, name)
        addEntry(section, name, value);
        fprintf('  Added %s to dictionary\n', name);
        return;
    end
    entry = getEntry(section, name);
    if isa(value, 'Simulink.ConfigSet')
        % ConfigSet handles never compare equal; compare their content
        same = isequal(getConfigSetParams(getValue(entry)), getConfigSetParams(value));
    else
        same = isequal(getValue(entry), value);
    end
    if ~same
        setValue(entry, value);
        fprintf('  Updated %s in dictionary\n', name);
    end
end

function p = getConfigSetParams(cs)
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

function setupModel(modelName, ddName)
    load_system(modelName);

    % Link the model to the dictionary
    if ~strcmp(get_param(modelName, 'DataDictionary'), ddName)
        set_param(modelName, 'DataDictionary', ddName);
        fprintf('  Linked %s to %s\n', modelName, ddName);
    end

    % Find an existing reference to main_cfg
    refName = '';
    csNames = getConfigSets(modelName);
    for k = 1:numel(csNames)
        c = getConfigSet(modelName, csNames{k});
        if isa(c, 'Simulink.ConfigSetRef') && strcmp(c.SourceName, 'main_cfg')
            refName = csNames{k};
            break;
        end
    end

    % Create it only if missing
    if isempty(refName)
        refName = 'main_cfg_ref';
        ref = Simulink.ConfigSetRef;
        ref.Name       = refName;
        ref.SourceName = 'main_cfg';   % resolved in the linked dictionary
        attachConfigSet(modelName, ref, true);   % true: rename if name taken
        refName = ref.Name;
        fprintf('  Attached config reference %s -> main_cfg\n', refName);
    end

    % Make it the active configuration
    active = getActiveConfigSet(modelName);
    if ~strcmp(active.Name, refName)
        setActiveConfigSet(modelName, refName);
        fprintf('  Active configuration is now %s\n', refName);
    end
end

% -------------------------------------------------------------------------
function tf = isProjectOpenAt(projectRoot)
    tf = false;
    try
        p = currentProject;   % errors if no project is open
        tf = strcmp(char(p.RootFolder), projectRoot);
    catch
    end
end

function addMissingFiles(prj, folder)
    if isempty(findFile(prj, folder))
        addFile(prj, folder);
    end
    files = dir(fullfile(folder, '**', '*.*'));
    files = files(~[files.isdir]);
    for j = 1:numel(files)
        fp = fullfile(files(j).folder, files(j).name);
        if isempty(findFile(prj, fp))
            addFile(prj, fp);
            fprintf('  Added file to project: %s\n', files(j).name);
        end
    end
end

function tf = isOnProjectPath(prj, folder)
    tf = false;
    for k = 1:numel(prj.ProjectPath)
        if strcmp(char(prj.ProjectPath(k).File), folder)
            tf = true;
            return;
        end
    end
end
