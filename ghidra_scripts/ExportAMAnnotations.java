// Export the current program's annotations before reimporting it.
// @category Analysis

import java.io.Writer;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.StandardOpenOption;

import com.google.gson.GsonBuilder;
import com.google.gson.JsonArray;
import com.google.gson.JsonObject;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.data.DataType;
import ghidra.program.model.data.Pointer;
import ghidra.program.model.listing.CommentType;
import ghidra.program.model.listing.Function;
import ghidra.program.model.listing.Variable;
import ghidra.program.model.symbol.Namespace;
import ghidra.program.model.symbol.SourceType;
import ghidra.program.model.symbol.SymbolType;

public class ExportAMAnnotations extends GhidraScript {
	private JsonObject typeSpec(DataType type) {
		JsonObject result = new JsonObject();
		if (type instanceof Pointer) {
			DataType target = ((Pointer) type).getDataType();
			result.add("pointer", target == null ? null : typeSpec(target));
			result.addProperty("size", type.getLength());
		}
		else {
			result.addProperty("path", type.getPathName());
		}
		return result;
	}

	private JsonObject variableSpec(Variable variable) {
		JsonObject result = new JsonObject();
		result.addProperty("name", variable.getName());
		result.add("type", typeSpec(variable.getDataType()));
		result.addProperty("storage", variable.getVariableStorage().getSerializationString());
		result.addProperty("first_use", variable.getFirstUseOffset());
		result.addProperty("comment", variable.getComment());
		return result;
	}

	private boolean isDecompilerOverride(Namespace namespace) {
		for (Namespace current = namespace; current != null; current = current.getParentNamespace()) {
			if ("override".equals(current.getName()) && current.getParentNamespace() instanceof Function) {
				return true;
			}
		}
		return false;
	}

	@Override
	public void run() throws Exception {
		if (currentProgram == null) {
			throw new IllegalStateException("Open the source program first.");
		}
		var listing = currentProgram.getListing();
		JsonObject snapshot = new JsonObject();
		snapshot.addProperty("format", 1);
		snapshot.addProperty("program", currentProgram.getName());
		snapshot.addProperty("sha256", currentProgram.getExecutableSHA256());
		snapshot.addProperty("language", currentProgram.getLanguageID().toString());
		snapshot.addProperty("image_base", currentProgram.getImageBase().toString());
		JsonArray functions = new JsonArray();
		JsonArray symbols = new JsonArray();
		JsonArray comments = new JsonArray();
		snapshot.add("functions", functions);
		snapshot.add("symbols", symbols);
		snapshot.add("comments", comments);
		var iterator = listing.getFunctions(true);
		while (iterator.hasNext()) {
			monitor.checkCancelled();
			var function = iterator.next();
			JsonArray locals = new JsonArray();
			for (var variable : function.getLocalVariables()) {
				if (variable.getSource() == SourceType.USER_DEFINED) {
					locals.add(variableSpec(variable));
				}
			}
			boolean signature = function.getSignatureSource() == SourceType.USER_DEFINED;
			if (function.getSymbol().getSource() != SourceType.USER_DEFINED && !signature && locals.isEmpty()) {
				continue;
			}
			JsonObject item = new JsonObject();
			item.addProperty("address", function.getEntryPoint().toString());
			item.addProperty("name", function.getSymbol().getSource() == SourceType.USER_DEFINED ? function.getName() : null);
			item.addProperty("signature", signature);
			item.add("locals", locals);
			item.addProperty("namespace", function.getParentNamespace().getName(true));
			if (signature) {
				item.add("return_type", typeSpec(function.getReturnType()));
				JsonArray parameters = new JsonArray();
				for (var parameter : function.getParameters()) {
					parameters.add(variableSpec(parameter));
				}
				item.add("parameters", parameters);
				item.addProperty("calling_convention", function.getCallingConventionName());
				item.addProperty("custom_storage", function.hasCustomVariableStorage());
			}
			functions.add(item);
		}
		var symbolIterator = currentProgram.getSymbolTable().getAllSymbols(true);
		while (symbolIterator.hasNext()) {
			monitor.checkCancelled();
			var symbol = symbolIterator.next();
			if (symbol.getSource() == SourceType.USER_DEFINED && symbol.getSymbolType() == SymbolType.LABEL &&
					symbol.getAddress().isMemoryAddress() && !isDecompilerOverride(symbol.getParentNamespace())) {
				JsonObject item = new JsonObject();
				item.addProperty("address", symbol.getAddress().toString());
				item.addProperty("name", symbol.getName());
				item.addProperty("namespace", symbol.getParentNamespace().getName(true));
				item.addProperty("primary", symbol.isPrimary());
				symbols.add(item);
			}
		}
		var addresses = listing.getCommentAddressIterator(currentProgram.getMemory(), true);
		CommentType[] kinds = { CommentType.EOL, CommentType.PRE, CommentType.POST, CommentType.PLATE, CommentType.REPEATABLE };
		while (addresses.hasNext()) {
			monitor.checkCancelled();
			var address = addresses.next();
			for (var kind : kinds) {
				String value = listing.getComment(kind, address);
				if (value != null) {
					JsonObject item = new JsonObject();
					item.addProperty("address", address.toString());
					item.addProperty("kind", kind.name());
					item.addProperty("text", value);
					comments.add(item);
				}
			}
		}
		var dest = askFile("Export annotations to JSON (choose a new file)", "Export");
		try (Writer writer = Files.newBufferedWriter(dest.toPath(), StandardCharsets.UTF_8,
				StandardOpenOption.CREATE_NEW, StandardOpenOption.WRITE)) {
			new GsonBuilder().setPrettyPrinting().serializeNulls().create().toJson(snapshot, writer);
		}
		println("Exported " + functions.size() + " functions, " + symbols.size() + " labels and " + comments.size() + " comments to " + dest);
		println("Keep this JSON and run RestoreAMAnnotations.java on the reimported program.");
	}
}
