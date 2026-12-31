git submodule sync
git submodule update --init build/Sharpmake
dotnet build ./build/Sharpmake/Sharpmake.sln --artifacts-path ./build/Sharpmake/output /p:Configuration=Release /p:Platform="Any CPU"
call generate_project.bat
