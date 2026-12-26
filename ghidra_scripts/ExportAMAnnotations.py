# Export the current program's analyst annotations before reimporting it.
# @category Analysis

import json
from ghidra.program.model.data import Pointer
from ghidra.program.model.listing import CommentType
from ghidra.program.model.symbol import SourceType, SymbolType


def text(value):
	return None if value is None else unicode(value)


def type_spec(data_type):
	if isinstance(data_type, Pointer):
		target = data_type.getDataType()
		return {'pointer': type_spec(target) if target is not None else None,
				'size': data_type.getLength()}
	return {'path': text(data_type.getPathName())}


def variable_spec(var):
	return {'name': text(var.getName()), 'type': type_spec(var.getDataType()),
			'storage': text(var.getVariableStorage().getSerializationString()),
			'first_use': var.getFirstUseOffset(), 'comment': text(var.getComment())}


def main():
	program = currentProgram
	if program is None:
		raise Exception('Open the source program first.')
	listing = program.getListing()
	snapshot = {'format': 1, 'program': text(program.getName()),
				'sha256': text(program.getExecutableSHA256()),
				'language': text(program.getLanguageID()),
				'image_base': text(program.getImageBase()),
				'functions': [], 'symbols': [], 'comments': []}
	functions = listing.getFunctions(True)
	while functions.hasNext():
		monitor.checkCancelled()
		function = functions.next()
		symbol = function.getSymbol()
		params = function.getParameters()
		locals_ = [variable_spec(v) for v in function.getLocalVariables()
				   if v.getSource() == SourceType.USER_DEFINED]
		signature = function.getSignatureSource() == SourceType.USER_DEFINED
		if symbol.getSource() == SourceType.USER_DEFINED or signature or locals_:
			info = {'address': text(function.getEntryPoint()),
					'name': text(function.getName()) if symbol.getSource() == SourceType.USER_DEFINED else None,
					'signature': signature, 'locals': locals_,
					'namespace': text(function.getParentNamespace().getName(True))}
			if signature:
				info.update({'return_type': type_spec(function.getReturnType()),
							 'parameters': [variable_spec(p) for p in params],
							 'calling_convention': text(function.getCallingConventionName()),
							 'custom_storage': bool(function.hasCustomVariableStorage())})
			snapshot['functions'].append(info)
	symbols = program.getSymbolTable().getAllSymbols(True)
	while symbols.hasNext():
		monitor.checkCancelled()
		symbol = symbols.next()
		if (symbol.getSource() == SourceType.USER_DEFINED and
				symbol.getSymbolType() == SymbolType.LABEL and
				symbol.getAddress().isMemoryAddress()):
			snapshot['symbols'].append({'address': text(symbol.getAddress()),
										'name': text(symbol.getName()),
										'namespace': text(symbol.getParentNamespace().getName(True)),
										'primary': bool(symbol.isPrimary())})
	comments = listing.getCommentAddressIterator(program.getMemory(), True)
	kinds = [CommentType.EOL, CommentType.PRE, CommentType.POST,
			 CommentType.PLATE, CommentType.REPEATABLE]
	while comments.hasNext():
		monitor.checkCancelled()
		address = comments.next()
		for kind in kinds:
			value = listing.getComment(kind, address)
			if value is not None:
				snapshot['comments'].append({'address': text(address), 'kind': text(kind.name()),
											 'text': text(value)})
	dest = askFile('Export annotations to JSON (choose a new file)', 'Export')
	if dest.exists():
		raise Exception('Refusing to overwrite an existing file: ' + text(dest))
	with open(text(dest.getAbsolutePath()), 'w') as stream:
		json.dump(snapshot, stream, indent=2, ensure_ascii=True)
	print('Exported %d functions, %d labels and %d comments to %s' %
		  (len(snapshot['functions']), len(snapshot['symbols']), len(snapshot['comments']), dest))
	print('Keep this JSON and run RestoreAMAnnotations.py on the reimported program.')


main()
