// Restore annotations exported by ExportAMAnnotations; review before saving.
// @category Analysis

import java.io.Reader;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.ArrayList;
import java.util.Objects;

import com.google.gson.JsonArray;
import com.google.gson.JsonObject;
import com.google.gson.JsonParser;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.data.BuiltInDataTypeManager;
import ghidra.program.model.data.DataType;
import ghidra.program.model.listing.CommentType;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.LocalVariableImpl;
import ghidra.program.model.listing.Parameter;
import ghidra.program.model.listing.ParameterImpl;
import ghidra.program.model.listing.VariableStorage;
import ghidra.program.model.symbol.SourceType;

public class RestoreAMAnnotations extends GhidraScript {
	private String nullableString(JsonObject item, String key) {
		return item.get(key).isJsonNull() ? null : item.get(key).getAsString();
	}

	private DataType resolveType(JsonObject spec) {
		var manager = currentProgram.getDataTypeManager();
		if (spec.has("pointer")) {
			var target = spec.get("pointer");
			return manager.getPointer(target.isJsonNull() ? null : resolveType(target.getAsJsonObject()), spec.get("size").getAsInt());
		}
		String path = spec.get("path").getAsString();
		DataType type = manager.getDataType(path);
		if (type == null) {
			type = BuiltInDataTypeManager.getDataTypeManager().getDataType(path);
		}
		if (type == null) {
			throw new IllegalArgumentException("Data type missing: " + path);
		}
		return type;
	}

	private VariableStorage storage(JsonObject item) throws Exception {
		return VariableStorage.deserialize(currentProgram, item.get("storage").getAsString());
	}

	private Address address(JsonObject item) {
		String text = item.get("address").getAsString();
		Address address = currentProgram.getAddressFactory().getAddress(text);
		if (address == null || !currentProgram.getMemory().contains(address)) {
			throw new IllegalArgumentException("Address is not mapped: " + text);
		}
		return address;
	}

	private void restoreFunction(JsonObject item) throws Exception {
		Address addr = address(item);
		Function function = currentProgram.getListing().getFunctionAt(addr);
		if (function == null) {
			throw new IllegalArgumentException("Missing function at " + addr + "; create it and rerun.");
		}
		if (!item.get("namespace").getAsString().equals(function.getParentNamespace().getName(true))) {
			throw new IllegalArgumentException("Function namespace differs at " + addr);
		}
		String name = nullableString(item, "name");
		if (name != null && !name.equals(function.getName()) && function.getSymbol().getSource() == SourceType.USER_DEFINED) {
			throw new IllegalArgumentException("Different user-defined function name already exists");
		}
		boolean signature = item.get("signature").getAsBoolean();
		if (signature && item.get("custom_storage").getAsBoolean()) {
			throw new IllegalArgumentException("Custom parameter storage requires manual restoration");
		}
		if (signature && function.getSignatureSource() == SourceType.USER_DEFINED) {
			throw new IllegalArgumentException("User-defined function signature already exists; review manually");
		}
		ArrayList<Parameter> parameters = new ArrayList<>();
		Parameter ret = null;
		if (signature) {
			for (var element : item.getAsJsonArray("parameters")) {
				JsonObject param = element.getAsJsonObject();
				Parameter p = new ParameterImpl(nullableString(param, "name"), resolveType(param.getAsJsonObject("type")), currentProgram);
				p.setComment(nullableString(param, "comment"));
				parameters.add(p);
			}
			ret = new ParameterImpl(null, resolveType(item.getAsJsonObject("return_type")), currentProgram);
		}
		if (name != null && !name.equals(function.getName())) {
			function.setName(name, SourceType.USER_DEFINED);
		}
		if (signature) {
			function.updateFunction(nullableString(item, "calling_convention"), ret, parameters,
				Function.FunctionUpdateType.DYNAMIC_STORAGE_ALL_PARAMS, false, SourceType.USER_DEFINED);
		}
		for (var element : item.getAsJsonArray("locals")) {
			JsonObject var = element.getAsJsonObject();
			var desiredStorage = storage(var);
			var type = resolveType(var.getAsJsonObject("type"));
			String localName = nullableString(var, "name");
			int firstUse = var.get("first_use").getAsInt();
			ghidra.program.model.listing.Variable existing = null;
			for (var candidate : function.getLocalVariables()) {
				if (candidate.getVariableStorage().equals(desiredStorage) && candidate.getFirstUseOffset() == firstUse) {
					existing = candidate;
					break;
				}
			}
			if (existing != null) {
				if (existing.getSource() == SourceType.USER_DEFINED) {
					if (!Objects.equals(existing.getName(), localName) || !existing.getDataType().isEquivalent(type) ||
							!Objects.equals(existing.getComment(), nullableString(var, "comment"))) {
						throw new IllegalArgumentException("Conflicting local variable " + localName);
					}
					continue;
				}
				existing.setDataType(type, SourceType.USER_DEFINED);
				existing.setName(localName, SourceType.USER_DEFINED);
				existing.setComment(nullableString(var, "comment"));
			}
			else {
				var local = new LocalVariableImpl(localName, firstUse, type, desiredStorage, currentProgram);
				local.setComment(nullableString(var, "comment"));
				function.addLocalVariable(local, SourceType.USER_DEFINED);
			}
		}
	}

	private void restoreSymbol(JsonObject item) throws Exception {
		Address addr = address(item);
		String name = item.get("name").getAsString();
		String namespace = item.get("namespace").getAsString();
		if (!"Global".equals(namespace)) {
			throw new IllegalArgumentException("Non-global namespace requires manual restoration: " + namespace);
		}
		var table = currentProgram.getSymbolTable();
		var primary = table.getPrimarySymbol(addr);
		if (item.get("primary").getAsBoolean() && primary != null && primary.getSource() == SourceType.USER_DEFINED &&
				!primary.getName().equals(name)) {
			throw new IllegalArgumentException("Different user-defined primary symbol exists");
		}
		ghidra.program.model.symbol.Symbol symbol = null;
		for (var candidate : table.getSymbols(addr)) {
			if (candidate.getName().equals(name) && candidate.getParentNamespace().getName(true).equals(namespace)) {
				symbol = candidate;
				break;
			}
		}
		if (symbol == null) {
			symbol = table.createLabel(addr, name, SourceType.USER_DEFINED);
		}
		if (item.get("primary").getAsBoolean()) {
			symbol.setPrimary();
		}
	}

	private void restoreComment(JsonObject item) {
		Address addr = address(item);
		CommentType kind = CommentType.valueOf(item.get("kind").getAsString());
		String value = item.get("text").getAsString();
		var listing = currentProgram.getListing();
		String old = listing.getComment(kind, addr);
		if (old != null && !old.equals(value)) {
			throw new IllegalArgumentException("Different comment already exists; not overwriting");
		}
		listing.setComment(addr, kind, value);
	}

	@Override
	public void run() throws Exception {
		if (currentProgram == null) {
			throw new IllegalStateException("Open the reimported program first.");
		}
		var src = askFile("Select the exported annotations JSON", "Restore");
		JsonObject snapshot;
		try (Reader reader = Files.newBufferedReader(src.toPath(), StandardCharsets.UTF_8)) {
			snapshot = JsonParser.parseReader(reader).getAsJsonObject();
		}
		if (snapshot.get("format").getAsInt() != 1) {
			throw new IllegalArgumentException("Unsupported snapshot format.");
		}
		String sourceHash = nullableString(snapshot, "sha256");
		String targetHash = currentProgram.getExecutableSHA256();
		String sourceLanguage = nullableString(snapshot, "language");
		String targetLanguage = currentProgram.getLanguageID().toString();
		String sourceBase = nullableString(snapshot, "image_base");
		String targetBase = currentProgram.getImageBase().toString();
		if (sourceHash == null || sourceHash.isEmpty() || targetHash == null || targetHash.isEmpty() ||
			!Objects.equals(sourceHash, targetHash) || !Objects.equals(sourceLanguage, targetLanguage) ||
			!Objects.equals(sourceBase, targetBase)) {
			throw new IllegalArgumentException("Refusing address-based restore: program metadata differs or hash is missing.\n" +
				"Snapshot: " + nullableString(snapshot, "program") + ", SHA-256=" + sourceHash +
				", language=" + sourceLanguage + ", image base=" + sourceBase + "\n" +
				"Current: " + currentProgram.getName() + ", SHA-256=" + targetHash +
				", language=" + targetLanguage + ", image base=" + targetBase);
		}
		ArrayList<String> errors = new ArrayList<>();
		for (String section : new String[] { "functions", "symbols", "comments" }) {
			JsonArray items = snapshot.getAsJsonArray(section);
			for (var element : items) {
				monitor.checkCancelled();
				JsonObject item = element.getAsJsonObject();
				try {
					switch (section) {
						case "functions": restoreFunction(item); break;
						case "symbols": restoreSymbol(item); break;
						case "comments": restoreComment(item); break;
						default: throw new IllegalStateException("Unknown section: " + section);
					}
				}
				catch (Exception e) {
					errors.add(section + " " + item.get("address") + ": " + e.getMessage());
				}
			}
		}
		println("Restore finished. No save was requested by this script.");
		if (errors.isEmpty()) {
			println("No restore errors reported. Review changes before saving.");
		}
		else {
			println(errors.size() + " items need attention:");
			for (String error : errors) {
				println("  " + error);
			}
		}
	}
}
