"""
UE 5.6 Editor Python Helper — Deterministic CSV -> UDataTable Importer.
Run inside UE 5.6 Editor via Output Log:
    py Scripts/ue_editor/import_datatables.py
Or headless:
    UnrealEditor-Cmd.exe Cornucopia.uproject -run=pythonscript -script=Scripts/ue_editor/import_datatables.py
"""

import os
import unreal

TABLE_SPECS = [
    ("DT_Items.csv", "DT_Items", "/Script/Cornucopia.ItemDataRow"),
    ("DT_CraftRecipes.csv", "DT_CraftRecipes", "/Script/Cornucopia.CraftRecipeRow"),
    ("DT_TributeTokens.csv", "DT_TributeTokens", "/Script/Cornucopia.TributeTokenRow"),
    ("DT_ArenaBiomes.csv", "DT_ArenaBiomes", "/Script/Cornucopia.ArenaBiomeRow"),
    ("DT_CornucopiaArchetypes.csv", "DT_CornucopiaArchetypes", "/Script/Cornucopia.CornucopiaArchetypeRow"),
    ("DT_ZonePhases.csv", "DT_ZonePhases", "/Script/Cornucopia.ZonePhaseRow"),
    ("DT_GamemakerEvents.csv", "DT_GamemakerEvents", "/Script/Cornucopia.GamemakerEventRow"),
]

DESTINATION_PACKAGE = "/Game/Cornucopia/Data"


def import_all_tables() -> None:
    project_dir = unreal.Paths.project_dir()
    tables_dir = os.path.normpath(os.path.join(project_dir, "Data", "Tables"))
    asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
    tasks = []

    for csv_name, asset_name, struct_path in TABLE_SPECS:
        csv_path = os.path.join(tables_dir, csv_name)
        if not os.path.isfile(csv_path):
            raise FileNotFoundError(f"Missing CSV table: {csv_path}")

        row_struct = unreal.load_object(None, struct_path)
        if row_struct is None:
            raise RuntimeError(f"Could not load UScriptStruct '{struct_path}'. Build C++ module first.")

        factory = unreal.CSVImportFactory()
        factory.automated_import_settings.import_type = unreal.CSVImportType.ECSV_DATA_TABLE
        factory.automated_import_settings.import_row_struct = row_struct

        task = unreal.AssetImportTask()
        task.filename = csv_path
        task.destination_path = DESTINATION_PACKAGE
        task.destination_name = asset_name
        task.replace_existing = True
        task.automated = True
        task.save = True
        task.factory = factory
        tasks.append(task)

    asset_tools.import_asset_tasks(tasks)
    unreal.EditorAssetLibrary.save_directory(DESTINATION_PACKAGE, only_if_is_dirty=False, recursive=True)
    unreal.log(f"[Cornucopia] Successfully imported {len(tasks)} DataTables into {DESTINATION_PACKAGE}")


if __name__ == "__main__":
    import_all_tables()
