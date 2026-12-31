git submodule sync
git submodule update build/Sharpmake
dotnet build ./build/Sharpmake/Sharpmake.sln --artifacts-path ./build/Sharpmake/output /p:Configuration=Release /p:Platform="Any CPU"
call generate_project.bat
