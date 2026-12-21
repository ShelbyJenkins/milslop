# Resource Manager

The Workbench hub. It opens a resource that has no editor window of its own,
such as a prefab or a config, in a tab of its main window.

## Document tabs

[LIVE] An opened resource is a tab of
`Arma4WorkbenchApp.ResourceManagerMain.QStackedWidget.TabbedWindow.DockingTabWidget.DockingTabBar`.
The tab shows the file name, with a `*` before it while the document has
unsaved changes. The window title stays the same. The tab bar is absent
while no resource is open.

[LIVE] A prefab opens for viewing, with an `Edit Prefab` button. A config
opens in a property grid.

[LIVE] Stock `OpenResource` replaces the document in the selected tab. When
that document has unsaved changes, Workbench first raises
`Save File Before Close` (`Arma4WorkbenchApp.QMessageBox`, no owner window)
with Yes, No and Cancel. The NET API reply waits for the answer.

[UNVERIFIED] More than one document tab. A change to a resource's import
settings, which Workbench keeps in the `.meta` file. A window layout that
moves the document tabs: the client looks for them at the path above and
takes a missing tab bar to mean no document.

## Module API

[LIVE] `GetNumContainers()` reports one slot. `GetContainer(0)` is null with
no document and with an open config. For an open prefab it holds a container
with an empty resource name. `BaseContainer.Set` on that container changes
the value it reports, marks nothing unsaved and writes nothing.

[LIVE] File > Save writes the selected document and clears its marker. So
does `Save()`, which also rewrites a config that has nothing unsaved.

[LIVE] Edit > Locate File in Resource Browser selects the document's file
there, and `GetResourceBrowserSelection` then returns its resource name.

## Save workflow

The client reads the tabs for the documents and their unsaved state. For
each unsaved one it selects the tab, locates its file as above through helper
`EWC_RmDocuments`, and saves it through the same helper's File > Save. The
file must be a registered file of the selected project. The client verifies
changed bytes, unchanged metadata and a clean tab.

[LIVE] A prefab open for viewing passed `save-all`, `reload-scripts` and
`close` with no file written, and stayed open across the script reload. A
config with nothing unsaved passed `save-all` the same way. `save-all`,
`reload-scripts`, `close` and `play` each saved an edited config first. An
edited config of another project stopped `save-all`, `reload-scripts` and
`close` before any save, with its tab still unsaved.
