% initEnvironment.m
% Opens the variable-access project, creating it on the first run.
% Run it from any folder. It never calls addpath: the project owns the path.

clc;
close all;

root       = fileparts(mfilename('fullpath'));
scriptsDir = fullfile(root, 'proj1-scripts');

% Is this project already open?
isOpen = false;
try
    openPrj = currentProject;
    isOpen  = strcmp(char(openPrj.RootFolder), root);
catch
    % no project open
end

if ~isOpen
    % Remove folders left on the path by older addpath calls. Otherwise
    % the project reports "already on the MATLAB search path" when it starts.
    stale = {fullfile(root, 'proj1'), scriptsDir};
    onPath = strsplit(path, pathsep);
    for k = 1:numel(stale)
        if any(strcmpi(onPath, stale{k}))
            rmpath(stale{k});
        end
    end

    % Call setupProject without putting its folder on the path: a function
    % in the current folder can be called directly. cd back afterwards.
    prevDir  = cd(scriptsDir);
    restore  = onCleanup(@() cd(prevDir));
    prj = setupProject();   % creates or opens the project, then syncs the dictionary and model
    clear restore;          % cd back now
else
    % Project is open, so proj1-scripts is on the path already
    prj = setupProject();
end

clear root scriptsDir openPrj isOpen stale onPath k prevDir restore
